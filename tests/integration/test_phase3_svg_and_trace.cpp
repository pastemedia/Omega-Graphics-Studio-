// SPDX-License-Identifier: GPL-3.0-or-later
#include "test_framework.hpp"

#include "omega/document/document.hpp"
#include "omega/formats/svg_sanitizer.hpp"
#include "omega/history/undo_stack.hpp"
#include "omega/tools/vector_shapes.hpp"
#include "omega/workers/inkscape_adapter.hpp"
#include "omega/workers/trace_studio.hpp"

#include <algorithm>

int main() {
    using namespace omega;

    {
        doc::VectorPath curve;
        curve.move_to(123456.123456789, 1.e-7);
        curve.cubic_to(200001.12345, 0.000123456789, 3.4, -9.8, 240000.025, 210000.125);
        auto round=formats::import_svg(formats::serialize_paths_to_svg({curve},250000,250000));
        OMEGA_CHECK(round.paths.size()==1 && round.paths[0].segments.size()==2);
        const auto& pts=round.paths.front().segments;
        OMEGA_CHECK(pts[0].x1==curve.segments[0].x1 && pts[0].y1==curve.segments[0].y1);
        OMEGA_CHECK(pts[1].x1==curve.segments[1].x1 && pts[1].y1==curve.segments[1].y1);
        OMEGA_CHECK(pts[1].x3==curve.segments[1].x3 && pts[1].y3==curve.segments[1].y3);
    }
    for(float alpha:{0.f,.5f,.9f,1.f}){
        auto path=tools::make_rectangle(Rect2d{0,0,12,12});
        path.fill=doc::FillStyle{{1,0,0,alpha},doc::FillRule::NonZero};
        path.stroke=doc::StrokeStyle{{0,1,0,alpha},1};
        auto round=formats::import_svg(formats::serialize_paths_to_svg({path},20,20));
        OMEGA_CHECK(round.paths.size()==1&&round.paths.front().fill->color.a==alpha&&
                    round.paths.front().stroke->color.a==alpha);
    }
    // 1. Hardened SVG round trip (gradients, EvenOdd, caps/joins, dasharray)
    {
        doc::VectorPath vp = tools::make_rectangle(Rect2d{5, 5, 40, 30});
        doc::FillStyle fs;
        fs.rule = doc::FillRule::EvenOdd;
        fs.kind = doc::PaintKind::LinearGradient;
        fs.linear_gradient = doc::LinearGradient{
            5, 5, 45, 5, {{0.0, {1, 0, 0, .25f}}, {1.0, {0, 0, 1, 1}}}};
        vp.fill = fs;
        doc::StrokeStyle st;
        st.color = {0.1f, 0.2f, 0.3f, 1.0f};
        st.width = 2.5;
        st.cap = doc::LineCap::Round;
        st.join = doc::LineJoin::Bevel;
        st.dash_array = {6.0, 4.0};
        vp.stroke = st;

        const std::string svg = formats::serialize_paths_to_svg({vp}, 100, 100);
        OMEGA_CHECK(svg.find("<linearGradient") != std::string::npos);
        OMEGA_CHECK(svg.find("evenodd") != std::string::npos);
        OMEGA_CHECK(svg.find("stroke-dasharray=\"6,4\"") != std::string::npos);

        const auto imp = formats::import_svg(svg);
        OMEGA_CHECK(imp.paths.size() == 1);
        OMEGA_CHECK(imp.paths[0].fill && imp.paths[0].fill->kind == doc::PaintKind::LinearGradient);
        OMEGA_CHECK(imp.paths[0].fill->linear_gradient->stops.front().color.a==.25f);
        OMEGA_CHECK(imp.paths[0].fill->rule == doc::FillRule::EvenOdd);
        OMEGA_CHECK(imp.paths[0].stroke && imp.paths[0].stroke->cap == doc::LineCap::Round);
        OMEGA_CHECK(imp.paths[0].stroke->join == doc::LineJoin::Bevel);
        OMEGA_CHECK(imp.paths[0].stroke->dash_array.size() == 2);
    }

    // 2. Shapes + quadratic curve Q + unsupported feature preservation + security blocks
    {
        const std::string mixed_svg =
            R"svg(<!DOCTYPE svg [<!ENTITY xxe SYSTEM "file:///etc/passwd">]>)svg"
            R"svg(<svg xmlns="http://www.w3.org/2000/svg" onload="alert(1)">)svg"
            R"svg(<defs><filter id="f1"><feGaussianBlur stdDeviation="2"/></filter></defs>)svg"
            R"svg(<script>bad()</script><foreignObject><div/></foreignObject>)svg"
            R"svg(<image href="https://evil.example/a.png"/>)svg"
            R"svg(<rect x="1" y="2" width="10" height="12" fill="#ff0000"/>)svg"
            R"svg(<circle cx="30" cy="30" r="8" fill="#00ff00"/>)svg"
            R"svg(<polygon points="0,0 10,0 5,10" fill="#0000ff"/>)svg"
            R"svg(<path d="M 0 0 Q 10 20 20 0 Z" fill="#112233"/>)svg"
            R"svg(</svg>)svg";
        const auto imp = formats::import_svg(mixed_svg);
        OMEGA_CHECK(imp.sanitization.had_threats());
        OMEGA_CHECK(imp.paths.size() == 4);
        OMEGA_CHECK(imp.preserved_raw_svg.find("<script") == std::string::npos);
        OMEGA_CHECK(imp.preserved_raw_svg.find("ENTITY") == std::string::npos);
        OMEGA_CHECK(std::find(imp.unsupported_features.begin(), imp.unsupported_features.end(),
                              "filter") != imp.unsupported_features.end());
        OMEGA_CHECK(imp.preserved_raw_svg.find("<filter") != std::string::npos);
    }

    // 3. Multi-op InkscapeAdapter (offline fallback or real CLI)
    {
        const doc::VectorPath a = tools::make_rectangle(Rect2d{0, 0, 20, 20});
        const doc::VectorPath b = tools::make_rectangle(Rect2d{10, 0, 20, 20});
        for (auto op : {tools::BooleanOp::Union, tools::BooleanOp::Intersection,
                        tools::BooleanOp::Difference, tools::BooleanOp::Exclusion}) {
            auto r = workers::InkscapeAdapter::boolean_op({a, b}, op, 64, 64);
            OMEGA_CHECK(r.ok() && !r.value().paths.empty());
        }
        auto off = workers::InkscapeAdapter::offset_path(a, 4.0, 64, 64);
        OMEGA_CHECK(off.ok() && !off.value().paths.empty());
    }

    // 4. TraceStudioController presets, split preview, full-res commit, simplification & undo
    {
        const auto p_logo = workers::TraceStudioSettings::for_preset(workers::VTracerPreset::Logo);
        const auto p_line = workers::TraceStudioSettings::for_preset(workers::VTracerPreset::LineArt);
        const auto p_flat = workers::TraceStudioSettings::for_preset(workers::VTracerPreset::FlatIllustration);
        const auto p_photo = workers::TraceStudioSettings::for_preset(workers::VTracerPreset::PhotoStylization);
        OMEGA_CHECK(!p_logo.binary_mode && p_line.binary_mode);
        OMEGA_CHECK(p_flat.color_precision == 5 && p_photo.speckle_filter_area == 8);

        doc::Document doc;
        doc.pixel_dimensions = {64, 64};
        history::UndoStack undo;
        history::CommandDispatcher dispatcher(undo);

        doc::Layer src;
        src.common.name = "LogoRaster";
        src.common.kind = doc::LayerKind::Raster;
        src.raster.tiles.fill_rect(6, 6, 52, 52, doc::Rgba8{230, 40, 40, 255});
        const Uuid src_id = src.common.id;
        OMEGA_CHECK(dispatcher.dispatch(doc, std::make_unique<cmd::AddLayerCommand>(std::move(src))).ok());

        auto preview_settings = p_logo;
        preview_settings.preview_max_dim = 32;
        auto preview = workers::TraceStudioController::generate_split_preview(
            *doc.find_layer(src_id), 64, 64, preview_settings, 0.5);
        OMEGA_CHECK(preview.ok());
        OMEGA_CHECK(preview.value().split_surface.width == 32 &&
                    preview.value().split_surface.height == 32);
        OMEGA_CHECK(preview.value().proxy_scale == 0.5);
        OMEGA_CHECK(preview.value().path_count >= 1);

        // Full-res commit preserving source raster layer and undoing in 1 step
        auto commit_settings = p_logo;
        commit_settings.simplify_epsilon = 0.5;
        commit_settings.max_node_warning = 2; // intentionally trigger warning
        const std::size_t undo_before = undo.undo_count();
        auto committed = workers::TraceStudioController::commit_full_resolution_trace(
            doc, dispatcher, src_id, commit_settings);
        OMEGA_CHECK(committed.ok());
        OMEGA_CHECK(committed.value().complexity_warning);
        OMEGA_CHECK(doc.find_layer(src_id) != nullptr); // source preserved!
        OMEGA_CHECK(doc.find_layer(committed.value().vector_layer_id) != nullptr);
        OMEGA_CHECK(undo.undo_count() == undo_before + 1);
        OMEGA_CHECK(undo.undo(doc).ok());
        OMEGA_CHECK(doc.find_layer(committed.value().vector_layer_id) == nullptr);
    }

    return omega_test::finish("integration.phase3_svg_and_trace");
}
