// SPDX-License-Identifier: GPL-3.0-or-later
#pragma once

#include "omega/foundation/result.hpp"
#include "omega/render/render_backend.hpp"

#include <cstdint>
#include <filesystem>
#include <span>
#include <vector>

namespace omega::formats {

Result<std::vector<uint8_t>> encode_png_rgba(const render::RenderSurface& surface);
Result<void> write_png_rgba(const std::filesystem::path& path,
                            const render::RenderSurface& surface);
Result<render::RenderSurface> decode_png_rgba_bytes(std::span<const uint8_t> png_bytes);
Result<render::RenderSurface> read_png_rgba(const std::filesystem::path& path);

} // namespace omega::formats
