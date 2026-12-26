// SPDX-License-Identifier: GPL-3.0-or-later
#pragma once

#include "omega/document/vector_path.hpp"
#include "omega/foundation/geometry.hpp"

#include <cstddef>
#include <optional>
#include <vector>

namespace omega::tools {

enum class HandleMode : uint8_t { Cusp, Smooth, Symmetric };

struct BezierNode {
    DocumentCoord anchor{};
    std::optional<DocumentCoord> handle_in;
    std::optional<DocumentCoord> handle_out;
    HandleMode mode = HandleMode::Cusp;
};

struct EditableBezierPath {
    std::vector<BezierNode> nodes;
    bool closed = false;
    std::optional<doc::FillStyle> fill;
    std::optional<doc::StrokeStyle> stroke;
};

doc::VectorPath to_vector_path(const EditableBezierPath& path);
EditableBezierPath from_vector_path(const doc::VectorPath& path);

// A single MoveTo-delimited contour within a styled, possibly compound path.
struct ContourRange { std::size_t first, end; };
std::vector<ContourRange> contours(const doc::VectorPath& path);
EditableBezierPath read_contour(const doc::VectorPath& path, ContourRange range);
void replace_contour(doc::VectorPath& path, ContourRange range, const EditableBezierPath& edit);
void reverse_curve(EditableBezierPath& path);
void sculpt_node(EditableBezierPath& path, std::size_t index, bool smooth);

class PenTool {
public:
    void begin();
    void add_anchor(DocumentCoord anchor, std::optional<DocumentCoord> handle_out = std::nullopt,
                    HandleMode mode = HandleMode::Cusp);
    void close();
    [[nodiscard]] EditableBezierPath finish();

private:
    EditableBezierPath current_;
};

class NodeEditor {
public:
    static std::optional<std::size_t> hit_test_anchor(const EditableBezierPath& path,
                                                      DocumentCoord pt, double tolerance = 6.0);
    static void move_anchor(EditableBezierPath& path, std::size_t idx, double dx, double dy);
    static void move_handle_out(EditableBezierPath& path, std::size_t idx, DocumentCoord new_pos);
    static void move_handle_in(EditableBezierPath& path, std::size_t idx, DocumentCoord new_pos);
    static void set_handle_mode(EditableBezierPath& path, std::size_t idx, HandleMode mode);
    static bool insert_node_at(EditableBezierPath& path, std::size_t seg_index, double t);
    static bool delete_node(EditableBezierPath& path, std::size_t idx);
};

// Ramer-Douglas-Peucker path simplification preserving style and closed loops.
doc::VectorPath simplify_path(const doc::VectorPath& input, double epsilon);

} // namespace omega::tools
