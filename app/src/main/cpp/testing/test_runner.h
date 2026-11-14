#pragma once
// Stage 13 — test runner + structured log
// Runs every stage smoke test in one process, prints a PASS/FAIL log line
// per test. Host-runnable; on device the same runner feeds logcat output.
// No proprietary game data — synthetic scenes only.

#include <cstdint>
#include <string>
#include <vector>

namespace tmnt::testing {

struct TestResult {
    std::string name;
    bool passed = false;
    std::string detail;
};

// Run all stage smoke tests, return results. Tests are pure-logic + host
// stubs — no Android API, no real assets.
std::vector<TestResult> runAllStages();

// Format results as a structured log block (one line per test + summary)
std::string formatLog(const std::vector<TestResult>& results);

} // namespace tmnt::testing
