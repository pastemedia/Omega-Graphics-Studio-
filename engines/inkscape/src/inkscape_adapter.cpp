// SPDX-License-Identifier: GPL-3.0-or-later
#include "omega/workers/inkscape_adapter.hpp"

#include "omega/formats/svg_sanitizer.hpp"
#include "omega/workers/process_runner.hpp"
#include "omega/workers/worker_protocol.hpp"

#include <fstream>
#include <sstream>

namespace omega::workers {

namespace {
const char* inkscape_action_for(tools::BooleanOp op) {
    switch (op) {
    case tools::BooleanOp::Union: return "path-union";
    case tools::BooleanOp::Intersection: return "path-intersection";
    case tools::BooleanOp::Difference: return "path-difference";
    case tools::BooleanOp::Exclusion: return "path-exclusion";
    }
    return "path-union";
}
} // namespace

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

Result<BooleanOpResult> InkscapeAdapter::boolean_op(const std::vector<doc::VectorPath>& inputs,
                                                    tools::BooleanOp op, double canvas_w,
                                                    double canvas_h) {
    if (inputs.empty()) {
        return Error{ErrorCode::InvalidArgument, "No input paths for boolean operation"};
    }
    const std::string input_svg = formats::serialize_paths_to_svg(inputs, canvas_w, canvas_h);
    const InkscapeCapabilities caps = probe_capabilities();

    if (caps.available) {
        ScopedJobDir job_dir("inkscape-bool");
        const auto in_file = job_dir.path() / "in.svg";
        const auto out_file = job_dir.path() / "out.svg";
        {
            std::ofstream ofs(in_file, std::ios::binary);
            ofs << input_svg;
        }
        const std::string actions = std::string("select-all;") + inkscape_action_for(op) +
                                    ";export-filename:" + out_file.string() + ";export-do";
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

    doc::VectorPath accum = inputs.front();
    for (std::size_t i = 1; i < inputs.size(); ++i) {
        accum = tools::boolean_op_native(accum, inputs[i], op);
    }

    const std::string raw_svg = formats::serialize_paths_to_svg({accum}, canvas_w, canvas_h);
    auto san = formats::sanitize_svg(raw_svg);
    BooleanOpResult res;
    res.sanitized_svg = san.sanitized_svg;
    res.sanitized_threats = san.removed_items;
    res.paths = formats::parse_svg_paths(san.sanitized_svg);
    res.engine_used = "omega-vector-native";
    return res;
}

Result<BooleanOpResult> InkscapeAdapter::boolean_union(const std::vector<doc::VectorPath>& inputs,
                                                       double canvas_w, double canvas_h) {
    return boolean_op(inputs, tools::BooleanOp::Union, canvas_w, canvas_h);
}

Result<BooleanOpResult> InkscapeAdapter::offset_path(const doc::VectorPath& input, double delta_px,
                                                     double canvas_w, double canvas_h) {
    const doc::VectorPath offset = tools::offset_path_native(input, delta_px);
    const std::string raw_svg = formats::serialize_paths_to_svg({offset}, canvas_w, canvas_h);
    auto san = formats::sanitize_svg(raw_svg);
    BooleanOpResult res;
    res.sanitized_svg = san.sanitized_svg;
    res.sanitized_threats = san.removed_items;
    res.paths = formats::parse_svg_paths(san.sanitized_svg);
    res.engine_used = "omega-vector-native";
    return res;
}

} // namespace omega::workers
