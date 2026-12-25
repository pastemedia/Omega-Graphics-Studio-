// SPDX-License-Identifier: GPL-3.0-or-later
#pragma once

#include "omega/foundation/result.hpp"
#include "omega/render/render_backend.hpp"

#include <filesystem>

namespace omega::formats {

Result<void> write_tiff_rgba(const std::filesystem::path& path,
                             const render::RenderSurface& surface,
                             double dpi_x = 300.0, double dpi_y = 300.0);

Result<render::RenderSurface> read_tiff_rgba(const std::filesystem::path& path);

} // namespace omega::formats
