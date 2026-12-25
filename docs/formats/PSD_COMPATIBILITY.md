# PSD Import Subset & Compatibility Matrix

**Status:** Phase 4 Baseline · **Header:** [psd_format.hpp](../../formats/include/omega/formats/psd_format.hpp)

Omega Graphics Studio supports a documented, safe subset of **Adobe Photoshop Document (`.psd`, version 1)** files and emits a structured [`CompatibilityReport`](../../formats/include/omega/formats/compatibility_report.hpp) describing every approximation or skipped feature.

## Supported Features

| Feature | Status | Notes |
|---|---|---|
| PSD v1 (`8BPS`, version `1`) | Supported | PSB (`.psb`, version `2`) explicitly rejected |
| Dimensions | Supported up to `30000×30000` (64M pixel cap) | Guards against malformed oversized allocations |
| Color Modes | `Grayscale (1)`, `RGB (3)`, `CMYK (4)` | CMYK converted to sRGB with warning |
| Bit Depths | `8-bit` native, `16-bit` down-converted | `16-bit` emits warning |
| Channel Compression | Raw (`0`) and PackBits RLE (`1`) | Bounds-checked per scanline |
| Layer Hierarchy | Nested groups (`lsct`/`lsdk`) | Reconstructed in Omega bottom-to-top order |
| Layer Names | Pascal strings & UTF-16BE `luni` | Full Unicode preserved |
| Layer Opacity & Visibility | Supported | Mapped directly |
| Blend Modes | `Normal`, `Multiply`, `Screen`, `Overlay` | Others fall back to `Normal` with warning |
| Image Resources | DPI (`0x03ED`), ICC presence (`0x040F`) | Applied to document metadata |
| Merged Image Fallback | Supported | Loaded when `layer_count == 0` |

## `CompatibilityReport` Warning Codes

| Code | Severity | Meaning |
|---|---|---|
| `PSD_DEPTH_DOWNCONVERTED` | `Warning` | 16-bit channels reduced to 8-bit |
| `PSD_COLOR_MODE_CONVERTED` | `Warning` | CMYK converted to sRGB working space |
| `PSD_UNSUPPORTED_BLEND_MODE` | `Warning` | Blend mode mapped to `Normal` |
| `PSD_TEXT_RASTERIZED` | `Warning` | Type layer (`TySh`) imported as raster pixels |
| `PSD_EFFECTS_UNSUPPORTED` | `Warning` | Layer styles (`lfx2`/`lrFX`) skipped |
| `PSD_SMART_OBJECT_RASTERIZED` | `Warning` | Smart Object (`SoLd`/`PlLd`) imported as raster pixels |
| `PSD_ADJUSTMENT_APPROXIMATED` | `Warning` | Adjustment layer metadata noted |
| `PSD_ICC_PROFILE_DETECTED` | `Info` | Embedded ICC profile resource (`0x040F`) present |
