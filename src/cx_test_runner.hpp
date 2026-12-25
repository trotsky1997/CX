// SPDX-License-Identifier: Apache-2.0
#pragma once
#include "cx.hpp"
#include <cstdint>
#include <optional>
#include <string_view>

namespace cx {
struct CxTestTarget {
    bool enabled = false, fail_fast = false;
    string name, tag, id, working_directory, name_regex;
    int repeat = 1;
    std::optional<std::uint64_t> seed, max_invocations;
    // Literal manifest values are nonsecret configuration. References contain
    // only parent variable names and are resolved immediately before launch.
    std::map<string, string> environment, environment_from;
    std::map<string, Strings> platform;
};
CxTestTarget cx_test_target(const Json& native);
Path cx_test_working_directory(const CxTestTarget&, const Path& base, const Options&);
string cx_test_platform_exclusion(const CxTestTarget&, const Machine&);
Strings cx_test_environment_names(const CxTestTarget&);
std::map<string, string> cx_test_environment(const CxTestTarget&, const Options&);
Json cx_test_public_settings(const Json& native, const CxTestTarget&);
Strings cx_test_arguments(const CxTestTarget&, const Options&, const string& exact_unit = {});
struct CxTestObservation {
    Json report;
    Json cases = Json::object();
    // Null means no validated child report; it is not a zero-count observation.
    Json invocations = nullptr;
    string problem;
    int passed = 0, failed = 0, skipped = 0;
};
// Consumes the explicit runner's JSON result. It does not run a tool, derive
// hashes or infer source coordinates from diagnostic text.
CxTestObservation cx_test_observation(std::string_view output, int process_exit, const string& target_id);
// Sum only validated invocation counters from executed runner envelopes.
Json cx_test_invocations_summary(const Json& unit_runners);
} // namespace cx
