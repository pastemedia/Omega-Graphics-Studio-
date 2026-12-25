// SPDX-License-Identifier: GPL-3.0-or-later
#pragma once

#include <cmath>
#include <cstdlib>
#include <iostream>
#include <string>

namespace omega_test {

inline int g_failures = 0;
inline int g_checks = 0;

inline void fail(const char* file, int line, const std::string& msg) {
    ++g_failures;
    std::cerr << "[FAIL] " << file << ":" << line << " -> " << msg << "\n";
}

inline int finish(const char* suite_name) {
    if (g_failures == 0) {
        std::cout << "[PASS] " << suite_name << " (" << g_checks << " checks)\n";
        return 0;
    }
    std::cerr << "[FAILED] " << suite_name << " (" << g_failures << "/" << g_checks
              << " checks failed)\n";
    return 1;
}

} // namespace omega_test

#define OMEGA_CHECK(cond)                                                                          \
    do {                                                                                           \
        ++omega_test::g_checks;                                                                    \
        if (!(cond)) {                                                                             \
            omega_test::fail(__FILE__, __LINE__, #cond);                                           \
        }                                                                                          \
    } while (false)

#define OMEGA_CHECK_NEAR(a, b, eps)                                                                \
    do {                                                                                           \
        ++omega_test::g_checks;                                                                    \
        if (std::abs((a) - (b)) > (eps)) {                                                         \
            omega_test::fail(__FILE__, __LINE__,                                                   \
                             std::string(#a) + " != " + std::string(#b));                          \
        }                                                                                          \
    } while (false)
