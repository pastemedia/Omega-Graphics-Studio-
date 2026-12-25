// SPDX-License-Identifier: GPL-3.0-or-later
#include "test_framework.hpp"

#include "omega/document/document.hpp"
#include "omega/formats/svg_sanitizer.hpp"
#include "omega/history/undo_stack.hpp"
#include "omega/workers/gegl_gimp_adapter.hpp"
#include "omega/workers/inkscape_adapter.hpp"
#include "omega/workers/vtracer_adapter.hpp"
#include "omega/workers/worker_protocol.hpp"

int main() {
    using namespace omega;

    // 1. VTracer Rust FFI spike -> sanitized SVG -> editable VectorLayer -> commit & undo
    const uint32_t w = 64, h = 64;
    std::vector<uint8_t> logo(w * h * 4, 0);
    for (uint32_t y = 8; y < 28; ++y) {
        for (uint32_t x = 8; x < 30; ++x) {
            const std::size_t i = (y * w + x) * 4;
            logo[i] = 220;
            logo[i + 1] = 30;
            logo[i + 2] = 40;
            logo[i + 3] = 255;
        }
    }
    for (uint32_t y = 32; y < 56; ++y) {
        for (uint32_t x = 24; x < 54; ++x) {
            const std::size_t i = (y * w + x) * 4;
            logo[i] = 20;
            logo[i + 1] = 110;
            logo[i + 2] = 235;
            logo[i + 3] = 255;
        }
    }
    auto traced = workers::VTracerAdapter::trace_rgba(logo.data(), w, h);
    OMEGA_CHECK(traced.ok());
    OMEGA_CHECK(traced.value().path_count == 2);
    OMEGA_CHECK(traced.value().node_count == 8);
    OMEGA_CHECK(traced.value().vector_layer.vector.paths.size() == 2);

    doc::Document doc;
    doc.pixel_dimensions = {64, 64};
    history::UndoStack undo;
    history::CommandDispatcher dispatcher(undo);

    const doc::Revision rev0 = doc.revision;
    const Uuid trace_layer_id = traced.value().vector_layer.common.id;
    OMEGA_CHECK(workers::WorkerCommitter::commit_if_fresh(
                    doc, dispatcher, rev0,
                    std::make_unique<cmd::AddLayerCommand>(traced.value().vector_layer))
                    .ok());
    OMEGA_CHECK(doc.find_layer(trace_layer_id) != nullptr);
    OMEGA_CHECK(undo.undo(doc).ok());
    OMEGA_CHECK(doc.find_layer(trace_layer_id) == nullptr);

    // 2. Stale revision rejection & cancellation token
    doc::Layer dummy;
    dummy.common.name = "StaleWorkerOutput";
    auto stale = workers::WorkerCommitter::commit_if_fresh(
        doc, dispatcher, rev0, std::make_unique<cmd::AddLayerCommand>(dummy));
    OMEGA_CHECK(!stale.ok());
    OMEGA_CHECK(stale.error().code == ErrorCode::StaleRevision);

    workers::CancellationToken token;
    token.cancel();
    auto cancelled = workers::WorkerCommitter::commit_if_fresh(
        doc, dispatcher, doc.revision, std::make_unique<cmd::AddLayerCommand>(dummy), &token);
    OMEGA_CHECK(!cancelled.ok());
    OMEGA_CHECK(cancelled.error().code == ErrorCode::Cancelled);

    // 3. SVG Sanitizer security test (XSS, event handler, XXE, external SSRF)
    const std::string malicious =
        R"svg(<!DOCTYPE svg [<!ENTITY xxe SYSTEM "file:///etc/passwd">]>)svg"
        R"svg(<svg xmlns="http://www.w3.org/2000/svg" onload="alert(1)">)svg"
        R"svg(<script>evil()</script>)svg"
        R"svg(<image href="http://attacker.example/steal.png"/>)svg"
        R"svg(<a xlink:href="javascript:alert(2)"><path d="M 0 0 L 10 0 L 10 10 Z" fill="#ff0000"/></a>)svg"
        R"svg(</svg>)svg";
    const auto san = formats::sanitize_svg(malicious);
    OMEGA_CHECK(san.had_threats());
    OMEGA_CHECK(san.sanitized_svg.find("<script") == std::string::npos);
    OMEGA_CHECK(san.sanitized_svg.find("onload=") == std::string::npos);
    OMEGA_CHECK(san.sanitized_svg.find("javascript:") == std::string::npos);
    OMEGA_CHECK(san.sanitized_svg.find("ENTITY") == std::string::npos);
    OMEGA_CHECK(san.sanitized_svg.find("attacker.example") == std::string::npos);
    OMEGA_CHECK(formats::parse_svg_paths(san.sanitized_svg).size() == 1);

    // 4. Inkscape boolean union spike (uses CLI if installed, offline fallback otherwise)
    doc::VectorPath a, b;
    a.move_to(0, 0); a.line_to(20, 0); a.line_to(20, 20); a.line_to(0, 20); a.close();
    a.fill = doc::FillStyle{{1, 0, 0, 1}, doc::FillRule::NonZero};
    b.move_to(10, 10); b.line_to(35, 10); b.line_to(35, 30); b.line_to(10, 30); b.close();
    b.fill = doc::FillStyle{{0, 0, 1, 1}, doc::FillRule::NonZero};
    auto union_res = workers::InkscapeAdapter::boolean_union({a, b}, 64, 64);
    OMEGA_CHECK(union_res.ok());
    OMEGA_CHECK(!union_res.value().paths.empty());

    // 5. GEGL/GIMP blur filter spike preserving source layer and validating alpha/ICC
    doc::Layer src_raster;
    src_raster.common.name = "Source";
    src_raster.common.kind = doc::LayerKind::Raster;
    src_raster.raster.tiles.fill_rect(10, 10, 20, 20, doc::Rgba8{255, 128, 64, 255});
    auto blur_res = workers::GeglGimpAdapter::apply_blur(src_raster, 2, 40, 40, "sRGB IEC61966-2.1");
    OMEGA_CHECK(blur_res.ok());
    OMEGA_CHECK(blur_res.value().width == 40 && blur_res.value().height == 40);
    OMEGA_CHECK(blur_res.value().validated_icc_profile == "sRGB IEC61966-2.1");
    // Original source edge pixel untouched while blurred layer softened edge
    OMEGA_CHECK(src_raster.raster.tiles.get_pixel(9, 15).a == 0);
    OMEGA_CHECK(blur_res.value().filtered_layer.raster.tiles.get_pixel(9, 15).a > 0);

    // 6. Worker Protocol v1 JSON serialization round trip
    workers::WorkerRequest req;
    req.job_id = "j-001";
    req.document_id = doc.id;
    req.base_revision = 42;
    req.engine = "vtracer";
    req.operation = "trace";
    const auto req_rt = workers::WorkerRequest::from_json(req.to_json());
    OMEGA_CHECK(req_rt.ok());
    OMEGA_CHECK(req_rt.value().job_id == "j-001" && req_rt.value().base_revision == 42);

    return omega_test::finish("integration.worker_spikes");
}
