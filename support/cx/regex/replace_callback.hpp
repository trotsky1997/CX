// SPDX-License-Identifier: Apache-2.0
#pragma once

#include <cx/regex.hpp>

#include <functional>
#include <string>
#include <vector>

namespace cx {

// Errors from the regex engine are preserved as RegexError. Callback errors
// are returned unchanged in callback_error.
struct RegexReplaceCallbackError {
    enum class Kind { regex_error, callback_error } kind = Kind::regex_error;
    RegexError regex_error{RegexErrorCode::engine_error};
    std::string callback_error;
};

// The callback receives views into the original input. captures[0] is the
// whole match; subsequent entries correspond to the regex's capture groups.
// An unmatched group is represented by an empty view. The returned string is
// copied into the bounded output before the next callback invocation.
using RegexReplaceCallback = std::function<Result<std::string, std::string>(
    TextView match, const std::vector<TextView>& captures)>;

[[nodiscard]] Result<std::string, RegexReplaceCallbackError>
regex_replace_callback(const Regex& regex, TextView input,
                       const RegexReplaceCallback& callback,
                       std::size_t max_replacements = 0);

} // namespace cx
