// SPDX-License-Identifier: GPL-3.0-or-later
#pragma once

#include "omega/foundation/result.hpp"
#include "omega/render/render_backend.hpp"

#include <filesystem>

namespace omega::formats {

Result<void> write_bmp_rgba(const std::filesystem::path& path,
                            const render::RenderSurface& surface);
Result<render::RenderSurface> read_bmp_rgba(const std::filesystem::path& path);

} // namespace omega::formats
