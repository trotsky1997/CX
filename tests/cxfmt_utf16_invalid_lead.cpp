// SPDX-License-Identifier: Apache-2.0
#include "cxfmt_range_edits.hpp"
#include <cassert>
#include <string>
int main() {
    using namespace cx::fmt;
    const std::string valid = "a\xF0\x90\x80\x80" "z";
    assert(utf16_offset(valid, {1, 2}) == 1);
    assert(utf16_offset(valid, {1, 3}) == 1);
    assert(utf16_offset(valid, {1, 4}) == 5);
    const std::string malformed = "a\xF8\x90\x80\x80" "z";
    // Invalid leading bytes and stray continuation bytes count individually
    // under the formatter's existing replacement-unit policy.
    for (std::size_t i = 1; i <= malformed.size(); ++i)
        assert(utf16_offset(malformed, {1, i+1}) == i);
    const std::string highest = "\xF4\x8F\xBF\xBF";
    assert(utf16_offset(highest, {1, 2}) == 0);
    assert(utf16_offset(highest, {1, 3}) == 4);
    const std::string out_of_range = "\xF4\x90\x80\x80";
    assert(utf16_offset(out_of_range, {1, 2}) == 1);
}
