// SPDX-License-Identifier: GPL-3.0-or-later
#pragma once

#include "omega/foundation/result.hpp"
#include "omega/render/render_backend.hpp"

#include <cstdint>
#include <filesystem>
#include <span>
#include <vector>

namespace omega::formats {

[[nodiscard]] bool has_jpeg_support() noexcept;
[[nodiscard]] bool has_webp_support() noexcept;

Result<std::vector<uint8_t>> encode_jpeg_rgba(const render::RenderSurface& surface,
                                              int quality = 90);
Result<void> write_jpeg_rgba(const std::filesystem::path& path,
                             const render::RenderSurface& surface, int quality = 90);
Result<render::RenderSurface> decode_jpeg_rgba_bytes(std::span<const uint8_t> bytes);
Result<render::RenderSurface> read_jpeg_rgba(const std::filesystem::path& path);

Result<std::vector<uint8_t>> encode_webp_rgba(const render::RenderSurface& surface,
                                              int quality = 90);
Result<void> write_webp_rgba(const std::filesystem::path& path,
                             const render::RenderSurface& surface, int quality = 90);
Result<render::RenderSurface> decode_webp_rgba_bytes(std::span<const uint8_t> bytes);
Result<render::RenderSurface> read_webp_rgba(const std::filesystem::path& path);

} // namespace omega::formats
