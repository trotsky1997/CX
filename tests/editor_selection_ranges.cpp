// SPDX-License-Identifier: Apache-2.0
#include "editor_selection_ranges.hpp"

#include <cassert>

using namespace cx::editor;
using cx::Json;
using cx::string;

namespace {

Json pos(int line, int character) {
    return {{"line", line}, {"character", character}};
}

Json range(int sl, int sc, int el, int ec) {
    return {{"start", pos(sl, sc)}, {"end", pos(el, ec)}};
}

void check_chain(const Json& selection, const Json& expected) {
    const Json* current = &selection;
    for (const auto& r : expected) {
        assert(current->at("range") == r);
        if (current->contains("parent")) current = &current->at("parent");
        else current = nullptr;
        if (!current) {
            assert(r == expected.back());
            return;
        }
    }
    assert(!current);
}

void nested_ranges() {
    const string source = "void f() {\n  int value = 1;\n}\n";
    const auto result = selection_ranges(source, Json::array({pos(1, 7), pos(1, 7)}));
    assert(result.size() == 2);
    assert(result[0] == result[1]);
    check_chain(result[0], Json::array({range(1, 6, 1, 11), range(1, 0, 1, 16),
        range(0, 9, 2, 1), range(0, 0, 3, 0)}));
}

void utf16_and_crlf() {
    const string source = "// \xF0\x9F\x98\x80\r\nint name;\r\n";
    const auto result = selection_ranges(source, Json::array({pos(1, 5)}));
    assert(result.size() == 1);
    check_chain(result[0], Json::array({range(1, 4, 1, 8), range(1, 0, 1, 9), range(0, 0, 2, 0)}));
}

void opaque_delimiters() {
    const string source = "{\n  \"}\"; /* ] */\n  x;\n}";
    const auto result = selection_ranges(source, Json::array({pos(2, 2)}));
    assert(result.size() == 1);
    check_chain(result[0], Json::array({range(2, 2, 2, 3), range(2, 0, 2, 4), range(0, 0, 3, 1)}));
}

void opaque_token_parents() {
    const string source = "const char* s = \"hello world\";\n";
    const auto result = selection_ranges(source, Json::array({pos(0, 18)}));
    check_chain(result[0], Json::array({range(0, 17, 0, 22), range(0, 16, 0, 29),
        range(0, 0, 0, 30), range(0, 0, 1, 0)}));
    const string raw = "auto s=R\"tag(\nhello world\n)tag\";\n";
    const auto multi = selection_ranges(raw, Json::array({pos(1,2)}));
    check_chain(multi[0], Json::array({range(1,0,1,5),range(1,0,1,11),
        range(0,7,2,5), range(0,0,3,0)}));
    const string comment = "int x; /* hello\nworld */ int y;\n";
    const auto crossing = selection_ranges(comment, Json::array({pos(0,12)}));
    check_chain(crossing[0], Json::array({range(0,10,0,15),range(0,7,1,8),range(0,0,2,0)}));
}

void empty_and_unmapped() {
    assert(selection_ranges("", Json::array()).empty());
    const auto empty = selection_ranges("", Json::array({pos(0, 0)}));
    assert(empty.size() == 1);
    check_chain(empty[0], Json::array({range(0, 0, 0, 0)}));
    const auto whitespace = selection_ranges("  \n", Json::array({pos(0, 1)}));
    check_chain(whitespace[0], Json::array({range(0, 1, 0, 1), range(0, 0, 0, 2), range(0, 0, 1, 0)}));
}

void invalid_positions() {
    for (const auto& positions : {Json(nullptr), Json::array({nullptr}),
             Json::array({Json{{"line", -1}, {"character", 0}}}),
             Json::array({Json{{"line", 0}, {"character", 1.5}}})}) {
        bool failed = false;
        try { (void)selection_ranges("abc", positions); }
        catch (const RpcFault& fault) { failed = fault.code == -32602; }
        assert(failed);
    }
}

} // namespace

int main() {
    nested_ranges();
    utf16_and_crlf();
    opaque_delimiters();
    opaque_token_parents();
    empty_and_unmapped();
    invalid_positions();
}
