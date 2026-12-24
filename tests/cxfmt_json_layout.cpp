// SPDX-License-Identifier: Apache-2.0
#include "../src/cxfmt_json_layout.hpp"

#include <cassert>
#include <string>
#include <string_view>

namespace {
using namespace cx::fmt;
using namespace cx::fmt::detail;

std::string render_json(std::string_view source, const Layout& layout) {
    assert(layout.gaps.size() == layout.document.tokens.size() + 1);
    std::string result;
    std::size_t end = 0;
    for (std::size_t i = 0; i < layout.document.tokens.size(); ++i) {
        const auto& token = layout.document.tokens[i];
        assert(token.begin >= end && token.end > token.begin && token.end <= source.size());
        assert(token.text == source.substr(token.begin, token.end - token.begin));
        result += layout.gaps[i];
        result += token.text;
        end = token.end;
    }
    result += layout.gaps.back();
    return result;
}

void check_format(std::string_view source, std::string_view expected, Style style = {}) {
    const auto layout = layout_json(source, style, "\n");
    assert(layout.document.diagnostics.empty());
    const auto text = render_json(source, layout);
    assert(text == expected);
    const auto again = layout_json(text, style, "\n");
    assert(again.document.diagnostics.empty());
    assert(render_json(text, again) == text);
    assert(again.document.tokens.size() == layout.document.tokens.size());
    for (std::size_t i = 0; i < layout.document.tokens.size(); ++i) {
        assert(again.document.tokens[i].kind == layout.document.tokens[i].kind);
        assert(again.document.tokens[i].text == layout.document.tokens[i].text);
    }
}

void check_error(std::string_view source, std::size_t offset) {
    const auto layout = layout_json(source, Style{}, "\n");
    assert(layout.document.diagnostics.size() == 1);
    const auto& error = layout.document.diagnostics.front();
    assert(error.error);
    assert(error.code == "json.syntax");
    assert(error.range.begin == offset);
    assert(error.range.end >= offset && error.range.end <= source.size());
    assert(!error.message.empty());
}
} // namespace

int main() {
    check_format("{}", "{}\n");
    check_format(" [ ]  ", "[]\n");
    check_format("true", "true\n");
    check_format(" null \r\n", "null\n");
    check_format("-0.00E+02", "-0.00E+02\n");
    check_format("{\"z\":1,\"a\":[true,null,{},[2,3]]}",
                 "{\n    \"z\": 1,\n    \"a\": [\n        true,\n        null,\n        {},\n        [\n            2,\n            3\n        ]\n    ]\n}\n");
    check_format("{\"b\":1,\"b\":2}", "{\n    \"b\": 1,\n    \"b\": 2\n}\n");
    check_format(R"({"a\u0062":"x\n\"\\\/", "n":1.2300e-04})",
                 "{\n    \"a\\u0062\": \"x\\n\\\"\\\\\\/\",\n    \"n\": 1.2300e-04\n}\n");
    check_format("{\"é\":\"日本語\"}", "{\n    \"é\": \"日本語\"\n}\n");

    Style style;
    style.indent_width = 2;
    style.newline = Newline::crlf;
    check_format("{\"a\":[1]}", "{\r\n  \"a\": [\r\n    1\r\n  ]\r\n}\r\n", style);
    style.use_tabs = true;
    style.final_newline = false;
    style.newline = Newline::lf;
    check_format("[[1],2]", "[\n\t[\n\t\t1\n\t],\n\t2\n]", style);

    const std::string source = " {\r\n  \"x\" : -12.50e+3\r\n } ";
    const auto layout = layout_json(source, Style{}, "\r\n");
    assert(layout.document.diagnostics.empty());
    assert(layout.document.tokens.size() == 5);
    assert(layout.document.tokens[0].begin == 1);
    assert(layout.document.tokens[1].begin == 6);
    assert(layout.document.tokens[3].kind == Kind::number);
    assert(layout.document.tokens[3].text == "-12.50e+3");
    assert(render_json(source, layout) == "{\r\n    \"x\": -12.50e+3\r\n}\r\n");

    check_error("", 0);
    check_error("   ", 3);
    check_error("{", 1);
    check_error("{a:1}", 1);
    check_error("{\"a\" 1}", 5);
    check_error("{\"a\":}", 5);
    check_error("[1,]", 3);
    check_error("{\"a\":1,}", 7);
    check_error("[1 2]", 3);
    check_error("[1}", 2);
    check_error("true false", 5);
    check_error("01", 1);
    check_error("-", 1);
    check_error("1.", 2);
    check_error("1e+", 3);
    check_error("truX", 3);
    check_error("\"abc", 0);
    check_error("\"\\q\"", 2);
    check_error("\"\\u12X4\"", 5);
    check_error("\"a\nb\"", 2);
    check_error("\"\xc0\xaf\"", 1);
    check_error("// comment\n{}", 0);
    const auto multiline = layout_json("{\n  \"a\": ]\n}", Style{}, "\n");
    assert(multiline.document.diagnostics.size() == 1);
    assert(multiline.document.diagnostics[0].position.line == 2);
    assert(multiline.document.diagnostics[0].position.column == 8);
    return 0;
}
