// SPDX-License-Identifier: GPL-3.0-or-later
#pragma once

#include "omega/document/vector_path.hpp"

#include <cstdint>

namespace omega::tools {

enum class BooleanOp : uint8_t { Union, Intersection, Difference, Exclusion };

doc::VectorPath boolean_op_native(const doc::VectorPath& a, const doc::VectorPath& b,
                                  BooleanOp op);

doc::VectorPath offset_path_native(const doc::VectorPath& path, double delta_px);

} // namespace omega::tools
