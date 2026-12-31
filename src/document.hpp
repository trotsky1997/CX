// SPDX-License-Identifier: Apache-2.0
#pragma once
// Value and error boundary for JSON records, independent of command options,
// build plans and compiler state. Use cx.hpp only where that state is needed.
#include <cx/json_profile.hpp>
#include <stdexcept>
#include <string>
#include <utility>
#include <vector>

namespace cx {
using Json = nlohmann::json;
using Strings = std::vector<std::string>;
using std::string;

namespace internal {
struct Failure : std::runtime_error {
    string code;
    Json evidence, diagnostics;
    Failure(string id, const string &msg) : std::runtime_error(msg), code(std::move(id)) {}
};
} // namespace internal
[[noreturn]] inline void fail(const string &id, const string &message) {
    throw internal::Failure(id, message);
}
string trim(string);
string join(const Strings &, const string &);
} // namespace cx
