// SPDX-License-Identifier: Apache-2.0
#include "diagnostic.hpp"
#include <climits>

int main() {
    using cx::compiler_messages;
    using cx::string;
    const auto rows = compiler_messages(
        "fix-it:orphan\n"
        "ERROR: dir:r:7:5: error: [CX2005] check this value\r\n"
        "fix-it:replace first\n\nfix-it:after blank\n"
        "a.cpp:8:2: note: value or borrow originates here\n"
        "a.cpp:9:4: note: state changed here\n"
        "ERROR: C:\\my path\\file:00012:03: native [-Wextra]\n"
        "x.cpp:1:2: warning: outer:0:5: fatal error: inner [-Winner]\n"
        "cx[compiler] skip\ncx[CX2001] borrow conflict\n"
        "fix-it:repair\ncx[not-closed");
    if (rows.size() != 7 || rows[0].at("source") != "ERROR: dir:r" ||
        rows[0].at("code") != "CX2005" || rows[0].at("category") != "nullable" ||
        rows[0].at("origin").at("line") != 8 || rows[0].at("invalidation").at("column") != 4 ||
        rows[0].at("fixits").size() != 2 || rows[0].at("fixits")[1] != "after blank") return 1;
    if (rows[3].at("source") != "C:\\my path\\file" || rows[3].at("line") != 12 ||
        rows[3].at("column") != 3 || rows[3].at("code") != "compiler" ||
        rows[3].at("message") != "native [-Wextra]") return 2;
    if (rows[4].at("source") != "x.cpp:1:2: warning: outer" || rows[4].at("line") != 0 ||
        rows[4].at("severity") != "fatal error" || rows[4].at("code") != "-Winner") return 3;
    if (rows[5].at("code") != "CX2001" || rows[5].at("fixits")[0] != "repair" ||
        rows[6].at("code") != "not-closed") return 4;

    const auto nums = compiler_messages("ERROR: a:0:1: no\nERROR: b:1:0: no\n"
        "ERROR: c:2147483648:1: no\nERROR: d:1:2147483648: no\n"
        "ERROR: e:2:3: \nERROR: f:2147483647:1: yes\nx:0:0: error: ");
    if (nums.size() != 2 || nums[0].at("line") != INT_MAX || nums[1].at("message") != "") return 5;
    const auto codes = compiler_messages("a:1:2: warning: one [-Wbad] trailing\n"
        "b:2:3: warning: two [-W]\nc:3:4: warning: three [-Wfirst[-Wsecond]\n"
        "d:5:6: warning: bad\rignored\n");
    if (codes.size() != 3 || codes[0].at("code") != "compiler" || codes[1].at("code") != "compiler" ||
        codes[2].at("code") != "-Wfirst[-Wsecond") return 6;
    const string prefix = "f:1:1: note: ";
    const string nul("ab\0cd", 5);
    const auto counted = compiler_messages(prefix + nul + "\n" + prefix + string(8300, 'x') + "\r\n");
    if (counted.size() != 2 || counted[0].at("message").get<string>() != nul ||
        counted[1].at("message").get<string>().size() != 8192 - prefix.size()) return 7;
    try {
        compiler_messages("src:2147483648:1: error: outside range");
        return 8;
    } catch (const std::out_of_range &) {}
    return 42;
}
