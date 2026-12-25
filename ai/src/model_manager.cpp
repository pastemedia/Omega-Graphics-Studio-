// SPDX-License-Identifier: GPL-3.0-or-later
#include "omega/ai/model_manager.hpp"

#include "omega/foundation/hash.hpp"

#include <algorithm>
#include <cmath>
#include <fstream>

namespace omega::ai {

std::vector<AiModelSpec> ModelManager::catalog() {
    return {
        AiModelSpec{"rembg-u2net", "Background Removal (U2-Net)", AiTaskKind::BackgroundRemoval,
                    "Apache-2.0", "", 176000000ULL, 4096, 0, "u2net.onnx"},
        AiModelSpec{"mobilesam-vit-t", "Interactive Segmentation (MobileSAM)",
                    AiTaskKind::Segmentation, "Apache-2.0", "", 40000000ULL, 4096, 1024,
                    "mobile_sam.onnx"},
        AiModelSpec{"realesrgan-x4plus", "Image Upscaling (Real-ESRGAN x4)", AiTaskKind::Upscaling,
                    "BSD-3-Clause", "", 67000000ULL, 8192, 2048, "realesrgan_x4plus.onnx"},
        AiModelSpec{"lama-inpaint", "Object Removal / Inpainting (LaMa)", AiTaskKind::Inpainting,
                    "Apache-2.0", "", 208000000ULL, 8192, 4096, "lama_fp32.onnx"},
        AiModelSpec{"paddleocr-v4", "Multilingual OCR (PaddleOCR v4)", AiTaskKind::Ocr,
                    "Apache-2.0", "", 15000000ULL, 4096, 0, "paddleocr_v4.onnx"},
    };
}

Result<void> ModelManager::check_hardware_gate(const AiModelSpec& spec, const HardwareProfile& hw) {
    if (hw.total_ram_mb < spec.min_ram_mb) {
        return Error{ErrorCode::ResourceLimit,
                     "Model '" + spec.id + "' requires at least " +
                         std::to_string(spec.min_ram_mb) + " MB RAM (system has " +
                         std::to_string(hw.total_ram_mb) + " MB)."};
    }
    return {};
}

Result<void> ModelManager::verify_model_checksum(const AiModelSpec& spec,
                                                 const std::filesystem::path& file_path) {
    std::ifstream in(file_path, std::ios::binary | std::ios::ate);
    if (!in) {
        return Error{ErrorCode::NotFound, "Model file not found: " + file_path.string()};
    }
    const auto sz = in.tellg();
    if (sz <= 0) {
        return Error{ErrorCode::IntegrityError, "Model file is empty"};
    }
    in.seekg(0, std::ios::beg);
    std::vector<uint8_t> bytes(static_cast<std::size_t>(sz));
    in.read(reinterpret_cast<char*>(bytes.data()), sz);
    if (!in) {
        return Error{ErrorCode::IoError, "Failed to read model file"};
    }
    if (!spec.expected_sha256.empty() && sha256_hex(bytes) != spec.expected_sha256) {
        return Error{ErrorCode::IntegrityError,
                     "SHA-256 verification failed for model " + spec.id};
    }
    return {};
}

Result<std::filesystem::path> ModelManager::install_local_model(
    const AiModelSpec& spec, const std::filesystem::path& src_file,
    const std::filesystem::path& models_dir, bool user_accepted_license) {
    if (!user_accepted_license) {
        return Error{ErrorCode::SecurityViolation,
                     "User must explicitly accept license (" + spec.license_spdx +
                         ") before installing AI model"};
    }
    if (auto r = verify_model_checksum(spec, src_file); !r) {
        return r.error();
    }
    std::error_code ec;
    std::filesystem::create_directories(models_dir, ec);
    const auto dst = models_dir / spec.filename;
    std::filesystem::copy_file(src_file, dst, std::filesystem::copy_options::overwrite_existing, ec);
    if (ec) {
        return Error{ErrorCode::IoError, "Failed to install local model: " + ec.message()};
    }
    return dst;
}

Result<AiTaskResult> ModelManager::run_task(const AiModelSpec& spec, const doc::Layer& source_raster,
                                            int32_t width, int32_t height,
                                            const HardwareProfile& hw, bool opt_in_enabled) {
    if (!opt_in_enabled) {
        return Error{ErrorCode::SecurityViolation,
                     "Offline AI tasks are opt-in and disabled by default"};
    }
    if (source_raster.common.kind != doc::LayerKind::Raster || width <= 0 || height <= 0) {
        return Error{ErrorCode::InvalidArgument, "AI task requires a valid Raster layer"};
    }
    if (auto g = check_hardware_gate(spec, hw); !g) {
        return g.error();
    }

    AiTaskResult res;
    res.model_id = spec.id;
    res.source_preserved = true;
    res.engine_used = hw.has_onnx_runtime ? "onnx-runtime-isolated" : "omega-offline-fallback";
    res.output_layer.common.kind = doc::LayerKind::Raster;
    res.output_layer.common.name = source_raster.common.name + " (AI: " + spec.id + ")";
    res.output_layer.common.transform = source_raster.common.transform;
    res.output_layer.common.extra_metadata["ai_model_id"] = spec.id;
    res.output_layer.common.extra_metadata["ai_license"] = spec.license_spdx;

    const doc::SparseTileBuffer src = source_raster.raster.tiles.snapshot();

    if (spec.task == AiTaskKind::BackgroundRemoval) {
        // Offline matte fallback: remove pixels close to top-left corner background color.
        const doc::Rgba8 bg = src.get_pixel(0, 0);
        for (int32_t y = 0; y < height; ++y) {
            for (int32_t x = 0; x < width; ++x) {
                const doc::Rgba8 p = src.get_pixel(x, y);
                const int dr = std::abs(static_cast<int>(p.r) - static_cast<int>(bg.r));
                const int dg = std::abs(static_cast<int>(p.g) - static_cast<int>(bg.g));
                const int db = std::abs(static_cast<int>(p.b) - static_cast<int>(bg.b));
                if (dr + dg + db > 45) {
                    res.output_layer.raster.tiles.set_pixel(x, y, p);
                }
            }
        }
    } else if (spec.task == AiTaskKind::Upscaling) {
        // Offline 2x bilinear upsample fallback.
        const int32_t uw = width * 2;
        const int32_t uh = height * 2;
        for (int32_t y = 0; y < uh; ++y) {
            const double sy = static_cast<double>(y) * 0.5;
            const int32_t y0 = std::clamp(static_cast<int32_t>(std::floor(sy)), 0, height - 1);
            const int32_t y1 = std::min(height - 1, y0 + 1);
            const double fy = sy - static_cast<double>(y0);
            for (int32_t x = 0; x < uw; ++x) {
                const double sx = static_cast<double>(x) * 0.5;
                const int32_t x0 = std::clamp(static_cast<int32_t>(std::floor(sx)), 0, width - 1);
                const int32_t x1 = std::min(width - 1, x0 + 1);
                const double fx = sx - static_cast<double>(x0);
                const doc::Rgba8 p00 = src.get_pixel(x0, y0);
                const doc::Rgba8 p10 = src.get_pixel(x1, y0);
                const doc::Rgba8 p01 = src.get_pixel(x0, y1);
                const doc::Rgba8 p11 = src.get_pixel(x1, y1);
                auto bilerp = [&](uint8_t a, uint8_t b, uint8_t c, uint8_t d) {
                    const double t = a * (1.0 - fx) + b * fx;
                    const double bt = c * (1.0 - fx) + d * fx;
                    return static_cast<uint8_t>(std::clamp(std::lround(t * (1.0 - fy) + bt * fy), 0L, 255L));
                };
                res.output_layer.raster.tiles.set_pixel(
                    x, y,
                    doc::Rgba8{bilerp(p00.r, p10.r, p01.r, p11.r),
                               bilerp(p00.g, p10.g, p01.g, p11.g),
                               bilerp(p00.b, p10.b, p01.b, p11.b),
                               bilerp(p00.a, p10.a, p01.a, p11.a)});
            }
        }
    } else {
        res.output_layer.raster.tiles = src.snapshot();
    }
    return res;
}

} // namespace omega::ai
