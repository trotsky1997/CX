// SPDX-License-Identifier: Apache-2.0
// Hosted differential driver. Link against the parser and safety providers of
// each revision and compare all results. Optional arguments are raw stderr files.
#include "cx.hpp"
#include <fstream>
#include <iostream>
#include <iterator>
#include <stdexcept>

using namespace cx;

namespace {
void emit(const string &input) {
    Json event{{"input", input}};
    try {
        event["rows"] = compiler_messages(input);
    } catch (const std::out_of_range &) {
        // A matched GNU coordinate outside int range throws during conversion.
        // Native out-of-range coordinates instead produce no record.
        event["exception"] = "out_of_range";
    }
    std::cout << event.dump() << '\n';
}

void locations() {
    const string fields[] = {"", "0", "1", "000", "00042", "2147483647", "2147483648",
        "18446744073709551616", " 7", "7 ", "7a", "+1", "-1", "2.5", "０", string("1\0", 2)};
    for (const auto &line : fields)
        for (const auto &column : fields) {
            const auto location = "src.cpp:" + line + ":" + column + ": ";
            emit(location + "error: invalid expression");
            emit("ERROR: " + location + "no viable overload");
        }

    const string files[] = {"", "src.cpp", "src with spaces/t.cpp", "C:\\path with spaces\\x.cpp",
        "dir:one:two.cpp", "a:1:2: note: nested.cpp", "ERROR: again.cpp", "源.cpp", "a\rb", string("a\0b", 3)};
    const string messages[] = {"", "plain message", "tail [-Wfoo]", "a:9:8: note: nested", "later:1:2: text",
        "intrinsic\rcarriage", string("left\0right", 10), "[CX2001] mutable call argument"};
    for (const auto &file : files)
        for (const auto &text : messages)
            for (const auto ending : {"", "\n", "\r\n", "\r\r\n"}) {
                const auto prefix = file + ":12:34: ";
                for (const auto severity : {"fatal error", "error", "warning", "note", "remark"})
                    emit(prefix + severity + ": " + text + ending);
                emit("ERROR: " + prefix + text + ending);
                // GNU wins if both grammars match the same line.
                emit("ERROR: " + prefix + "warning: " + text + ending);
            }
}

void suffixes_and_context() {
    for (const auto text : {"[-W]", "[-Wextra]", "x[-Wone][-Wtwo]", "x[-Wone] text",
                            "x[-Wfoo=1]", "[-Wfoo[-Wbar]", "[-Wtrailing] ", "[-W all]", "[-wcase]",
                            "[-Wbracket]]", "[-Wextra] [other]", "[-Wno-error=narrowing]"}) {
        emit(string("a.cpp:12:4: warning: ") + text);
        emit(string("ERROR: a.cpp:12:4: ") + text);
    }
    for (const auto text : {"", "\n\n", "fix-it:first", "fix-it:", "cx[", "cx[]", "cx[bad",
                            "cx[compiler]", "cx[compiler] ignored", "cx[compiler-more]", "cx[CX2001] conflict",
                            "fix-it:note.cpp:1:2: error: priority", "cx[x] a.cpp:1:2: note: priority",
                            "x:1:2:error: none", "x:1:2: error:none", "ERROR: path:1:2: ",
                            "x:1:2: error: one\nnoise\nfix-it:first\r\nfix-it:second",
                            "x:1:2: error: one\nfix-it:\ny:3:4: note: two\nfix-it:three",
                            "x:1:2: error: one\nERROR: bad:0:2: invalid\nfix-it:before"})
        emit(text);

    const string prefix = "x:1:2: warning: ";
    const string suffix = "[-Wcheck]";
    for (size_t size : {8191, 8192, 8193, 16384}) {
        const auto full = prefix + string(size - prefix.size() - suffix.size(), 'q') + suffix;
        emit(full + "\r\ny:2:3: note: after\n");
        emit(string(size, 'f') + ":1:1: error: after limit");
        emit("cx[tool] " + string(size, 'y') + "\nfix-it:" + string(size, 'z'));
    }
}

void safety() {
    for (const auto range : {std::pair{1001, 1016}, {1100, 1110}, {2001, 2011},
                             {2099, 2099}, {3001, 3010}, {9999, 9999}})
        for (int n = range.first; n <= range.second; ++n) {
            const auto tag = "[CX" + std::to_string(n) + "] conflict";
            emit("cx" + tag);
            emit("a.cpp:4:8: error: " + tag +
                 "\nb.cpp:2:1: note: value or borrow originates here"
                 "\nc.cpp:3:2: note: state changed here");
        }
    emit("a:1:2: error: [CX2001] conflict\nb:3:4: note: explanation\nc:4:5: note: state changed here");
    emit("a:1:2: error: [CX2001] conflict\nb:3:4: warning: reset\nc:4:5: note: state changed here");
    emit("a:1:2: error: [CX2001] first\nb:3:4: error: [CX2002] second"
         "\nc:4:5: note: value or borrow originates here");
}
} // namespace

int main(int argc, char **argv) {
    locations();
    suffixes_and_context();
    safety();
    for (int i = 1; i < argc; ++i) {
        std::ifstream input(argv[i], std::ios::binary);
        if (!input)
            return 2;
        emit(string(std::istreambuf_iterator<char>(input), {}));
        if (input.bad())
            return 3;
    }
    return std::cout.flush() ? 0 : 1;
}
