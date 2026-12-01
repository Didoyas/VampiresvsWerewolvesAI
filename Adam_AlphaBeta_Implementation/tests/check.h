// check.h - Minimal test helpers shared by all test programs (no framework).
//
//   CHECK(condition);          counts the check, prints the line if it fails
//   return check_summary();    at the end of main: prints "N/M checks passed",
//                              returns 0 if all passed, 1 otherwise

#pragma once

#include <iostream>

inline int g_failures = 0;
inline int g_checks = 0;

#define CHECK(cond)                                                           \
    do {                                                                      \
        ++g_checks;                                                           \
        if (!(cond)) {                                                        \
            ++g_failures;                                                     \
            std::cerr << "FAILED " << __FILE__ << ":" << __LINE__ << ": " #cond << "\n"; \
        }                                                                     \
    } while (0)

inline int check_summary() {
    std::cout << g_checks - g_failures << "/" << g_checks << " checks passed\n";
    return g_failures == 0 ? 0 : 1;
}
