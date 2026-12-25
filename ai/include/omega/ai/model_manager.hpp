// SPDX-License-Identifier: GPL-3.0-or-later
#pragma once

#include "omega/document/layer.hpp"
#include "omega/foundation/result.hpp"

#include <cstdint>
#include <filesystem>
#include <string>
#include <vector>

namespace omega::ai {

enum class AiTaskKind : uint8_t {
    BackgroundRemoval,
    Segmentation,
    Upscaling,
    Inpainting,
    Ocr
};

struct HardwareProfile {
    uint64_t total_ram_mb = 8192;
    uint64_t available_vram_mb = 0;
    bool has_onnx_runtime = false;
};

struct AiModelSpec {
    std::string id{};
    std::string display_name{};
    AiTaskKind task = AiTaskKind::BackgroundRemoval;
    std::string license_spdx{};
    std::string expected_sha256{};
    uint64_t size_bytes = 0;
    uint64_t min_ram_mb = 4096;
    uint64_t recommended_vram_mb = 0;
    std::string filename{};
};

struct AiTaskResult {
    doc::Layer output_layer{};
    std::string engine_used{};
    std::string model_id{};
    bool source_preserved = true;
};

class ModelManager {
public:
    [[nodiscard]] static std::vector<AiModelSpec> catalog();
    [[nodiscard]] static Result<void> check_hardware_gate(const AiModelSpec& spec,
                                                          const HardwareProfile& hw);
    static Result<void> verify_model_checksum(const AiModelSpec& spec,
                                              const std::filesystem::path& file_path);
    static Result<std::filesystem::path> install_local_model(
        const AiModelSpec& spec, const std::filesystem::path& src_file,
        const std::filesystem::path& models_dir, bool user_accepted_license);

    // Executes an opt-in offline AI task into a NEW layer while always preserving source_raster.
    static Result<AiTaskResult> run_task(const AiModelSpec& spec, const doc::Layer& source_raster,
                                         int32_t width, int32_t height, const HardwareProfile& hw,
                                         bool opt_in_enabled);
};

} // namespace omega::ai
