// SPDX-License-Identifier: Apache-2.0
// Hosted differential corpus. Link the same driver against each revision
// and compare the full byte streams, including all JSON metadata.
#include "diagnostic.hpp"
#include <iostream>

using namespace cx;

namespace {
void emit(const string &input, const Json &rows = nullptr) {
    std::cout << diagnostic_rows("compiler", input, rows).dump() << '\n';
}

void linker_records() {
    const string fields[] = {
        "1", "0000000000000123456", "000000", "1234", "-2", "0", "2.4", "2?", "-0",
        " 1", "9 ", "+42", "2147483647", "2147483648", "-2147483648", "9223372036854775808",
        string("1\0x", 3), "４２", string(4096, '9'), string(4096, '0') + "1", "",
        "0999999999", "0x12", "3e6", "-2147483649"};
    const string markers[] = {"undefined reference to ", "undefined symbol: ",
                              "multiple definition of ", "duplicate symbol: "};
    const string symbols[] = {"ordinary", "`single joined'", "'foo' after", " spaced  ",
                              string("A\0B", 3), "中文符號", "abc\t", string(299, 'y') + "汉字"};
    for (const auto &field : fields)
        for (const auto &marker : markers)
            for (const auto &symbol : symbols)
                for (const auto ending : {"\r\n", "\n", ""})
                    for (const auto source : {"a.cpp", "ld: b.cpp", "C:\\foo bar\\main.cpp"})
                        emit(string("linking fixture\n\n") + source + ":" + field +
                             ":(.text+0x12): " + marker + symbol + ending);
}

void compiler_records() {
    const string messages[] = {
        "#error test", "static assertion failed: huh", "'name' was not declared in this scope",
        "no member named 't'", "use of deleted function", "call to deleted constructor",
        "conversion from 'A' to 'B' is ambiguous", "cannot convert 'a' to 'b'", "no matching function",
        "expected ';' at end of statement", "module file not found", "failed to read compiled module",
        "does not name a type", "invalid initialization of reference", "constraints not satisfied",
        "[CX2222] simple", "other", "no member named ‘name’"};
    const string notes[] = {
        "evaluated to false", "candidate function not viable: no known conversion from 'int' to 'long'",
        "instantiation of Foo", "declared here", "standard note", "is invalid", "other"};
    for (const auto &message : messages)
        for (const auto &note : notes)
            emit("", Json::array({{{"severity", "error"}, {"message", message}, {"code", "compiler"}},
                                  {{"severity", "note"}, {"message", note}}}));
}
} // namespace

int main() {
    linker_records();
    compiler_records();
    const string head = "linking big\nundefined symbol: first\n";
    for (int size : {4194303, 4194304, 4194305})
        emit(head + string(size - head.size(), 'x'));
    emit("linking x\nld: duplicate symbol: g\nundefined symbol: a\n");
    return std::cout.flush() ? 0 : 1;
}
