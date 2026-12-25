// SPDX-License-Identifier: GPL-3.0-or-later
#pragma once

#include "omega/foundation/result.hpp"

#include <string>
#include <vector>

namespace omega::workers {

struct ProcessOutput {
    int exit_code = -1;
    std::string stdout_text;
    std::string stderr_text;
};

// Safe argument-array subprocess runner (zero shell interpolation; Windows JobObject support).
Result<ProcessOutput> run_process_args(const std::string& executable,
                                       const std::vector<std::string>& args,
                                       int timeout_ms = 15000);

std::string find_executable_on_path(const std::string& name);

} // namespace omega::workers
