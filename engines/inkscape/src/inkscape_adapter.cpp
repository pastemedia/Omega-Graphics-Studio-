// SPDX-License-Identifier: GPL-3.0-or-later
#include "omega/workers/inkscape_adapter.hpp"

#include "omega/formats/svg_sanitizer.hpp"
#include "omega/workers/process_runner.hpp"
#include "omega/workers/worker_protocol.hpp"

#include <algorithm>
#include <fstream>
#include <limits>
#include <sstream>

namespace omega::workers {

InkscapeCapabilities InkscapeAdapter::probe_capabilities() {
    InkscapeCapabilities caps;
    const std::string exe = find_executable_on_path("inkscape");
    if (exe.empty()) {
        return caps;
    }
    caps.available = true;
    caps.executable = exe;
    if (auto v = run_process_args(exe, {"--version"})) {
        caps.version = v.value().stdout_text;
    }
    if (auto a = run_process_args(exe, {"--action-list"})) {
        std::istringstream iss(a.value().stdout_text);
        std::string line;
        while (std::getline(iss, line)) {
            if (!line.empty()) {
                const auto colon = line.find(':');
                caps.supported_actions.push_back(colon == std::string::npos ? line
                                                                            : line.substr(0, colon));
            }
        }
    }
    return caps;
}

Result<BooleanOpResult> InkscapeAdapter::boolean_union(const std::vector<doc::VectorPath>& inputs,
                                                       double canvas_w, double canvas_h) {
    if (inputs.empty()) {
        return Error{ErrorCode::InvalidArgument, "No input paths for boolean union"};
    }
    const std::string input_svg = formats::serialize_paths_to_svg(inputs, canvas_w, canvas_h);
    const InkscapeCapabilities caps = probe_capabilities();

    if (caps.available) {
        ScopedJobDir job_dir("inkscape-union");
        const auto in_file = job_dir.path() / "in.svg";
        const auto out_file = job_dir.path() / "out.svg";
        {
            std::ofstream ofs(in_file, std::ios::binary);
            ofs << input_svg;
        }
        const std::string actions =
            "select-all;path-union;export-filename:" + out_file.string() + ";export-do";
        auto proc = run_process_args(caps.executable, {in_file.string(), "--actions=" + actions});
        if (proc && proc.value().exit_code == 0 && std::filesystem::exists(out_file)) {
            std::ifstream ifs(out_file, std::ios::binary);
            std::ostringstream oss;
            oss << ifs.rdbuf();
            auto san = formats::sanitize_svg(oss.str());
            BooleanOpResult res;
            res.sanitized_svg = san.sanitized_svg;
            res.sanitized_threats = san.removed_items;
            res.paths = formats::parse_svg_paths(san.sanitized_svg);
            res.engine_used = "inkscape-cli";
            return res;
        }
    }

    // Native offline fallback: compute combined closed bounding-polygon union.
    double min_x = std::numeric_limits<double>::max();
    double min_y = std::numeric_limits<double>::max();
    double max_x = std::numeric_limits<double>::lowest();
    double max_y = std::numeric_limits<double>::lowest();
    for (const auto& vp : inputs) {
        for (const auto& seg : vp.segments) {
            if (seg.cmd == doc::PathCmd::MoveTo || seg.cmd == doc::PathCmd::LineTo) {
                min_x = std::min(min_x, seg.x1);
                min_y = std::min(min_y, seg.y1);
                max_x = std::max(max_x, seg.x1);
                max_y = std::max(max_y, seg.y1);
            } else if (seg.cmd == doc::PathCmd::CubicTo) {
                min_x = std::min({min_x, seg.x1, seg.x2, seg.x3});
                min_y = std::min({min_y, seg.y1, seg.y2, seg.y3});
                max_x = std::max({max_x, seg.x1, seg.x2, seg.x3});
                max_y = std::max({max_y, seg.y1, seg.y2, seg.y3});
            }
        }
    }
    doc::VectorPath merged;
    merged.move_to(min_x, min_y);
    merged.line_to(max_x, min_y);
    merged.line_to(max_x, max_y);
    merged.line_to(min_x, max_y);
    merged.close();
    merged.fill = inputs.front().fill;

    const std::string raw_svg = formats::serialize_paths_to_svg({merged}, canvas_w, canvas_h);
    auto san = formats::sanitize_svg(raw_svg);
    BooleanOpResult res;
    res.sanitized_svg = san.sanitized_svg;
    res.sanitized_threats = san.removed_items;
    res.paths = formats::parse_svg_paths(san.sanitized_svg);
    res.engine_used = "omega-vector-fallback";
    return res;
}

} // namespace omega::workers
