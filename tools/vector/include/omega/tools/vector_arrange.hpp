// SPDX-License-Identifier: GPL-3.0-or-later
#pragma once

#include "omega/document/document.hpp"
#include "omega/history/undo_stack.hpp"

#include <vector>

namespace omega::tools {

enum class AlignEdge : uint8_t { Left, CenterX, Right, Top, CenterY, Bottom };
enum class DistributeAxis : uint8_t { Horizontal, Vertical };

Result<void> align_layers(doc::Document& doc, history::CommandDispatcher& dispatcher,
                          const std::vector<Uuid>& layer_ids, AlignEdge edge);

Result<void> distribute_layers(doc::Document& doc, history::CommandDispatcher& dispatcher,
                               const std::vector<Uuid>& layer_ids, DistributeAxis axis);

} // namespace omega::tools
