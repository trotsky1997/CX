#pragma once
// SPDX-License-Identifier: Apache-2.0

#include <iosfwd>
#include <string>

#include "cx/test/unit.hpp"

namespace cx::test {

// Returns the runner's exit code, or 2 for invalid arguments or no selection.
int run_main(const Registry& registry, int argc, char** argv,
             std::ostream& out, std::ostream& err);

namespace runner_detail {

enum class Format { human, json, junit, tap, jsonl, junit_suites };

struct Options {
    bool list = false;
    bool fail_fast = false;
    bool capture_output = false;
    int repeat = 1;
    std::optional<std::uint64_t> seed;
    std::optional<std::size_t> max_invocations;
    std::string filter;
    std::string name, tag, id, name_regex;
    Format format = Format::human;
};

// On failure, error contains a diagnostic suitable for displaying to the user.
bool parse_options(int argc, char** argv, Options& options, std::string& error);

} // namespace runner_detail
} // namespace cx::test
