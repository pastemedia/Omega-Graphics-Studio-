// SPDX-License-Identifier: GPL-3.0-or-later
#pragma once

#include "omega/document/vector_path.hpp"
#include "omega/foundation/result.hpp"
#include "omega/tools/boolean_ops.hpp"

#include <string>
#include <vector>

namespace omega::workers {

struct InkscapeCapabilities {
    bool available = false;
    std::string executable;
    std::string version;
    std::vector<std::string> supported_actions;
};

struct BooleanOpResult {
    std::vector<doc::VectorPath> paths;
    std::string sanitized_svg;
    std::string engine_used;
    std::vector<std::string> sanitized_threats;
};

class InkscapeAdapter {
public:
    static InkscapeCapabilities probe_capabilities();

    static Result<BooleanOpResult> boolean_op(const std::vector<doc::VectorPath>& inputs,
                                              tools::BooleanOp op, double canvas_w,
                                              double canvas_h);

    static Result<BooleanOpResult> boolean_union(const std::vector<doc::VectorPath>& inputs,
                                                 double canvas_w, double canvas_h);

    static Result<BooleanOpResult> offset_path(const doc::VectorPath& input, double delta_px,
                                               double canvas_w, double canvas_h);
};

} // namespace omega::workers
