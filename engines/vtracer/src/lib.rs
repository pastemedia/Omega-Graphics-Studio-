// SPDX-License-Identifier: GPL-3.0-or-later
//! Native Rust raster-to-vector tracing engine (Phase 0 spike, std-only).
//! Supports color/binary modes, 4 presets, speckle filtering, run-length rectangle
//! merging grouped by quantized color layer, SVG emission, and complexity warnings.

use std::collections::{BTreeMap, BTreeSet, VecDeque};
use std::ffi::CString;
use std::os::raw::c_char;
use std::slice;

#[repr(C)]
#[derive(Debug, Clone, Copy)]
pub struct OmegaVTracerConfig {
    pub mode: u32,
    pub preset: u32,
    pub color_precision: u32,
    pub speckle_filter_area: u32,
    pub max_node_warning: u32,
}

#[repr(C)]
#[derive(Debug)]
pub struct OmegaVTracerResult {
    pub svg_utf8: *mut c_char,
    pub path_count: u32,
    pub node_count: u32,
    pub complexity_warning: u8,
    pub status_code: i32,
}

#[derive(Debug, Clone)]
pub struct TraceOutput {
    pub svg: String,
    pub path_count: u32,
    pub node_count: u32,
    pub complexity_warning: bool,
}

pub fn default_config_for_preset(preset: u32) -> OmegaVTracerConfig {
    match preset {
        1 => OmegaVTracerConfig {
            // Line Art
            mode: 1,
            preset: 1,
            color_precision: 2,
            speckle_filter_area: 2,
            max_node_warning: 25000,
        },
        2 => OmegaVTracerConfig {
            // Flat Illustration
            mode: 0,
            preset: 2,
            color_precision: 5,
            speckle_filter_area: 4,
            max_node_warning: 25000,
        },
        3 => OmegaVTracerConfig {
            // Photo Stylization
            mode: 0,
            preset: 3,
            color_precision: 3,
            speckle_filter_area: 8,
            max_node_warning: 30000,
        },
        _ => OmegaVTracerConfig {
            // Logo
            mode: 0,
            preset: 0,
            color_precision: 6,
            speckle_filter_area: 4,
            max_node_warning: 20000,
        },
    }
}

fn quantize_channel(val: u8, bits: u32) -> u8 {
    let b = bits.clamp(1, 8);
    if b == 8 {
        return val;
    }
    let shift = 8 - b;
    let step = 1u32 << shift;
    let bucket = (val as u32) / step;
    let centered = (bucket * step + (step / 2)).min(255);
    centered as u8
}

fn quantize_pixel(r: u8, g: u8, b: u8, a: u8, cfg: &OmegaVTracerConfig) -> Option<(u8, u8, u8)> {
    if a < 16 {
        return None;
    }
    // Unpremultiply safely if semi-transparent
    let (sr, sg, sb) = if a == 255 {
        (r, g, b)
    } else {
        let af = a as f32 / 255.0;
        (
            ((r as f32 / af).min(255.0)) as u8,
            ((g as f32 / af).min(255.0)) as u8,
            ((b as f32 / af).min(255.0)) as u8,
        )
    };
    if cfg.mode == 1 {
        let luma = (0.299 * sr as f32 + 0.587 * sg as f32 + 0.114 * sb as f32) as u8;
        if luma < 128 {
            return Some((0, 0, 0));
        }
        return None;
    }
    Some((
        quantize_channel(sr, cfg.color_precision),
        quantize_channel(sg, cfg.color_precision),
        quantize_channel(sb, cfg.color_precision),
    ))
}

/// Traces premultiplied RGBA8 pixels into grouped closed vector SVG paths.
pub fn trace_rgba(rgba: &[u8], width: u32, height: u32, cfg: &OmegaVTracerConfig) -> Result<TraceOutput, String> {
    let w = width as usize;
    let h = height as usize;
    if w == 0 || h == 0 {
        return Err("image dimensions must be positive".to_string());
    }
    let expected = w.checked_mul(h).and_then(|v| v.checked_mul(4)).ok_or("image size overflow")?;
    if rgba.len() < expected {
        return Err("RGBA buffer smaller than width*height*4".to_string());
    }

    // Quantize pixels
    let mut quantized: Vec<Option<(u8, u8, u8)>> = Vec::with_capacity(w * h);
    for i in 0..(w * h) {
        let off = i * 4;
        quantized.push(quantize_pixel(rgba[off], rgba[off + 1], rgba[off + 2], rgba[off + 3], cfg));
    }

    // Connected-component speckle filter
    let mut visited = vec![false; w * h];
    let mut queue = VecDeque::new();
    let min_area = cfg.speckle_filter_area.max(1) as usize;
    for y in 0..h {
        for x in 0..w {
            let idx = y * w + x;
            if visited[idx] {
                continue;
            }
            let Some(color) = quantized[idx] else {
                visited[idx] = true;
                continue;
            };
            let mut comp = Vec::new();
            visited[idx] = true;
            queue.push_back((x, y));
            while let Some((cx, cy)) = queue.pop_front() {
                comp.push(cy * w + cx);
                let neighbors = [
                    (cx.wrapping_sub(1), cy),
                    (cx + 1, cy),
                    (cx, cy.wrapping_sub(1)),
                    (cx, cy + 1),
                ];
                for (nx, ny) in neighbors {
                    if nx < w && ny < h {
                        let nidx = ny * w + nx;
                        if !visited[nidx] && quantized[nidx] == Some(color) {
                            visited[nidx] = true;
                            queue.push_back((nx, ny));
                        }
                    }
                }
            }
            if comp.len() < min_area {
                for p in comp {
                    quantized[p] = None;
                }
            }
        }
    }

    type Rgb = (u8, u8, u8);
    type RectPx = (usize, usize, usize, usize);
    type RunKey = (usize, usize, Rgb);

    // Merge horizontal runs vertically into maximal clean rectangles per color layer
    let mut color_rects: BTreeMap<Rgb, Vec<RectPx>> = BTreeMap::new();
    let mut active: BTreeMap<RunKey, usize> = BTreeMap::new();

    for y in 0..h {
        let mut row_runs: BTreeSet<RunKey> = BTreeSet::new();
        let mut x = 0;
        while x < w {
            let Some(color) = quantized[y * w + x] else {
                x += 1;
                continue;
            };
            let x0 = x;
            while x < w && quantized[y * w + x] == Some(color) {
                x += 1;
            }
            row_runs.insert((x0, x, color));
        }

        // Close active runs that ended
        let mut finished = Vec::new();
        for (key, start_y) in &active {
            if !row_runs.contains(key) {
                finished.push((*key, *start_y));
            }
        }
        for (key, start_y) in finished {
            active.remove(&key);
            color_rects.entry(key.2).or_default().push((key.0, start_y, key.1, y));
        }

        // Start new active runs
        for key in &row_runs {
            active.entry(*key).or_insert(y);
        }
    }

    for (key, start_y) in active {
        color_rects.entry(key.2).or_default().push((key.0, start_y, key.1, h));
    }

    let mut svg = String::new();
    svg.push_str(&format!(
        "<svg xmlns=\"http://www.w3.org/2000/svg\" width=\"{}\" height=\"{}\" viewBox=\"0 0 {} {}\">\n",
        width, height, width, height
    ));

    let mut path_count: u32 = 0;
    let mut node_count: u32 = 0;
    for ((r, g, b), rects) in color_rects {
        let hex = format!("#{:02x}{:02x}{:02x}", r, g, b);
        svg.push_str(&format!("  <g fill=\"{}\">\n", hex));
        for (x0, y0, x1, y1) in rects {
            svg.push_str(&format!(
                "    <path d=\"M {} {} L {} {} L {} {} L {} {} Z\" fill=\"{}\"/>\n",
                x0, y0, x1, y0, x1, y1, x0, y1, hex
            ));
            path_count = path_count.saturating_add(1);
            node_count = node_count.saturating_add(4);
        }
        svg.push_str("  </g>\n");
    }
    svg.push_str("</svg>\n");

    let warning = cfg.max_node_warning > 0 && node_count > cfg.max_node_warning;
    Ok(TraceOutput {
        svg,
        path_count,
        node_count,
        complexity_warning: warning,
    })
}

/// C-ABI entry point consumed by C++ engines/vtracer adapter.
///
/// # Safety
/// - `rgba` must be non-null and point to at least `width * height * 4` readable bytes.
/// - `config`, if non-null, must point to a valid, properly aligned [`OmegaVTracerConfig`].
/// - `out_result` must be non-null and point to writable memory for [`OmegaVTracerResult`].
/// - On success, the caller must release `out_result.svg_utf8` with [`omega_vtracer_free_result`].
#[no_mangle]
pub unsafe extern "C" fn omega_vtracer_trace_rgba(
    rgba: *const u8,
    width: u32,
    height: u32,
    config: *const OmegaVTracerConfig,
    out_result: *mut OmegaVTracerResult,
) -> i32 {
    if rgba.is_null() || out_result.is_null() {
        return -1;
    }
    let cfg = if config.is_null() {
        default_config_for_preset(0)
    } else {
        *config
    };
    let len = match (width as usize).checked_mul(height as usize).and_then(|v| v.checked_mul(4)) {
        Some(n) => n,
        None => return -2,
    };
    let pixels = slice::from_raw_parts(rgba, len);
    match trace_rgba(pixels, width, height, &cfg) {
        Ok(res) => {
            let cstr = match CString::new(res.svg) {
                Ok(s) => s,
                Err(_) => return -3,
            };
            *out_result = OmegaVTracerResult {
                svg_utf8: cstr.into_raw(),
                path_count: res.path_count,
                node_count: res.node_count,
                complexity_warning: if res.complexity_warning { 1 } else { 0 },
                status_code: 0,
            };
            0
        }
        Err(_) => {
            *out_result = OmegaVTracerResult {
                svg_utf8: std::ptr::null_mut(),
                path_count: 0,
                node_count: 0,
                complexity_warning: 0,
                status_code: -4,
            };
            -4
        }
    }
}

/// Frees the SVG string buffer allocated by [`omega_vtracer_trace_rgba`].
///
/// # Safety
/// - `result`, if non-null, must point to a valid, properly aligned [`OmegaVTracerResult`].
/// - If `result.svg_utf8` is non-null, it must have been returned by [`omega_vtracer_trace_rgba`]
///   and must not have been freed previously.
#[no_mangle]
pub unsafe extern "C" fn omega_vtracer_free_result(result: *mut OmegaVTracerResult) {
    if result.is_null() {
        return;
    }
    let ptr = (*result).svg_utf8;
    if !ptr.is_null() {
        drop(CString::from_raw(ptr));
        (*result).svg_utf8 = std::ptr::null_mut();
    }
}

#[cfg(test)]
mod tests {
    use super::*;

    #[test]
    fn traces_two_color_logo_and_filters_speckle() {
        let w = 32u32;
        let h = 32u32;
        let mut rgba = vec![0u8; (w * h * 4) as usize];
        // Red block (10x10)
        for y in 2..12 {
            for x in 2..12 {
                let i = ((y * w + x) * 4) as usize;
                rgba[i] = 240;
                rgba[i + 1] = 20;
                rgba[i + 2] = 20;
                rgba[i + 3] = 255;
            }
        }
        // Blue block (10x10)
        for y in 16..26 {
            for x in 14..24 {
                let i = ((y * w + x) * 4) as usize;
                rgba[i] = 20;
                rgba[i + 1] = 40;
                rgba[i + 2] = 230;
                rgba[i + 3] = 255;
            }
        }
        // Single-pixel speckle noise (should be dropped by speckle_filter_area=4)
        let n = ((30 * w + 30) * 4) as usize;
        rgba[n] = 0;
        rgba[n + 1] = 255;
        rgba[n + 2] = 0;
        rgba[n + 3] = 255;

        let cfg = default_config_for_preset(0);
        let res = trace_rgba(&rgba, w, h, &cfg).expect("trace succeeded");
        assert_eq!(res.path_count, 2);
        assert_eq!(res.node_count, 8);
        assert!(!res.complexity_warning);
        assert!(res.svg.contains("<path d="));
    }

    #[test]
    fn triggers_complexity_warning_when_threshold_exceeded() {
        let w = 8u32;
        let h = 8u32;
        let mut rgba = vec![0u8; (w * h * 4) as usize];
        for y in 0..h {
            for x in 0..w {
                let i = ((y * w + x) * 4) as usize;
                if (x + y) % 2 == 0 {
                    rgba[i] = 255;
                    rgba[i + 3] = 255;
                }
            }
        }
        let cfg = OmegaVTracerConfig {
            mode: 0,
            preset: 0,
            color_precision: 8,
            speckle_filter_area: 1,
            max_node_warning: 16,
        };
        let res = trace_rgba(&rgba, w, h, &cfg).expect("trace succeeded");
        assert!(res.node_count > 16);
        assert!(res.complexity_warning);
    }

    #[test]
    fn binary_mode_ignores_light_pixels() {
        let mut rgba = vec![255u8; 4 * 4 * 4];
        // Make top-left 2x2 black
        for y in 0..2 {
            for x in 0..2 {
                let i = (y * 4 + x) * 4;
                rgba[i] = 0;
                rgba[i + 1] = 0;
                rgba[i + 2] = 0;
                rgba[i + 3] = 255;
            }
        }
        let cfg = default_config_for_preset(1);
        let res = trace_rgba(&rgba, 4, 4, &cfg).expect("binary trace succeeded");
        assert_eq!(res.path_count, 1);
        assert!(res.svg.contains("#000000"));
    }
}
