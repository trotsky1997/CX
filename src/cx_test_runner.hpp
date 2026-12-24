// SPDX-License-Identifier: Apache-2.0
#pragma once
#include "cx.hpp"
#include <cstdint>
#include <optional>
#include <string_view>

namespace cx {
struct CxTestTarget {
    bool enabled = false, fail_fast = false;
    string name, tag, id;
    int repeat = 1;
    std::optional<std::uint64_t> seed, max_invocations;
};
CxTestTarget cx_test_target(const Json& native);
Strings cx_test_arguments(const CxTestTarget&, const Options&, const string& exact_unit = {});
struct CxTestObservation {
    Json report;
    Json cases = Json::object();
    string problem;
    int passed = 0, failed = 0, skipped = 0;
};
// Consumes the explicit runner's JSON result. It does not run a tool, derive
// hashes or infer source coordinates from diagnostic text.
CxTestObservation cx_test_observation(std::string_view output, int process_exit, const string& target_id);
} // namespace cx
