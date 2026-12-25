// SPDX-License-Identifier: Apache-2.0
#pragma once
#include "cx.hpp"
#include <span>
#include <string_view>

namespace cx {
// Pure Windows argv serialization as UTF-16 code units. No process creation,
// shell expansion, filesystem access or host wchar_t assumption.
inline std::u16string windows_quote_argument(std::u16string_view arg) {
    if (arg.find(u'\0') != std::u16string_view::npos)
        fail("arguments", "NUL in Windows command line argument");
    std::u16string result = u"\"";
    std::size_t backslashes = 0;
    for (char16_t c : arg) {
        if (c == u'\\') {
            ++backslashes;
            continue;
        }
        result.append(c == u'"' ? 2 * backslashes + 1 : backslashes, u'\\');
        backslashes = 0;
        result += c;
    }
    result.append(2 * backslashes, u'\\');
    result += u'"';
    return result;
}

inline std::u16string windows_command_line(std::u16string_view executable,
                                           std::span<const std::u16string> arguments) {
    if (executable.empty())
        fail("arguments", "Windows executable must not be empty");
    auto result = windows_quote_argument(executable);
    for (const auto& argument : arguments) {
        result += u' ';
        result += windows_quote_argument(argument);
    }
    if (result.size() >= 32767)
        fail("arguments", "Windows process command line exceeds 32766 UTF-16 code units");
    return result;
}
} // namespace cx
