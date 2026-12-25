// SPDX-License-Identifier: GPL-3.0-or-later
#pragma once

#include "omega/document/document.hpp"
#include "omega/foundation/result.hpp"
#include "omega/history/undo_stack.hpp"

namespace omega::tools {

struct RetouchSettings {
    double radius = 12.0;
    double hardness = 0.5;
    float opacity = 1.0f;
};

class CloneStampTool {
public:
    static Result<void> apply_stamp(doc::Document& doc, history::CommandDispatcher& dispatcher,
                                    Uuid layer_id, double src_x, double src_y, double dst_x,
                                    double dst_y, const RetouchSettings& cfg);
};

class HealingBrushTool {
public:
    // Transfers high-frequency texture delta from source patch onto destination local color mean.
    static Result<void> apply_heal(doc::Document& doc, history::CommandDispatcher& dispatcher,
                                   Uuid layer_id, double src_x, double src_y, double dst_x,
                                   double dst_y, const RetouchSettings& cfg);
};

} // namespace omega::tools
