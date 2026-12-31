// SPDX-License-Identifier: Apache-2.0
#include "cxfmt.hpp"

using namespace cx::fmt;
namespace {
bool bad_config(std::string_view source, std::string_view code) {
    const auto parsed = parse_config(source);
    return !parsed.ok && !parsed.diagnostics.empty() &&
           std::string_view(parsed.diagnostics[0].code.data(), parsed.diagnostics[0].code.size()) == code;
}
}

int main() {
    const auto parsed = parse_config(
        "exclude=['vendor/**',\"lib/\\u03B1\"]\ngenerated=true\n[style]\n"
        "indentWidth=2\ncontinuation-indent=0\ncolumnLimit=0\nmaximumBlankLines=4\n"
        "useTabs=true\nbreak-blocks=false\nfinalNewline=false\npreserveUppercaseMacros=false\n"
        "macros=['Declare']\nnewline='crlf'\nincludeOrder='sort'\nbrace-style='allman'\n");
    const auto& style = parsed.style;
    if (!parsed.ok || !parsed.include_generated || parsed.exclude.size() != 2 ||
        parsed.exclude[0] != "vendor/**" || parsed.exclude[1] != "lib/\xce\xb1" ||
        style.indent_width != 2 || style.continuation_indent != 0 || style.column_limit != 0 ||
        style.maximum_blank_lines != 4 || !style.use_tabs || style.break_blocks ||
        style.final_newline || style.preserve_uppercase_macros || style.macros.size() != 1 ||
        style.macros[0] != "Declare" || style.newline != Newline::crlf || !style.sort_includes ||
        style.brace_style != BraceStyle::allman) return 1;
    const auto inline_style = parse_config("generated=-2\nstyle={ indent-width=2.0, useTabs=0, columnLimit=false }");
    if (!inline_style.ok || !inline_style.include_generated || inline_style.style.indent_width != 2 ||
        inline_style.style.use_tabs || inline_style.style.column_limit != 0) return 2;
    const auto dotted = parse_config("style.\"column\\u004cimit\"=0x50\n");
    if (!dotted.ok || dotted.style.column_limit != 80) return 3;
    if (!bad_config("style.columnLimit=0\nstyle.column-limit=80", "CXFMT202") ||
        !bad_config("style.column-limit=80\nstyle.columnLimit=0", "CXFMT202") ||
        !bad_config("style.indentWidth=2.25", "CXFMT202") ||
        !bad_config("style.indentWidth=nan", "CXFMT202") ||
        !bad_config("style.columnLimit=1e100", "CXFMT202") ||
        !bad_config("style.columnLimit='0'", "CXFMT202") ||
        !bad_config("style.newline=1979-05-27", "CXFMT202") ||
        !bad_config("style.macros=[\"a\\u0000b\"]", "CXFMT202") ||
        !bad_config("exclude=['']", "CXFMT202") ||
        !bad_config("exclude=[\"a\\nb\"]", "CXFMT202") ||
        !bad_config("generated=1.0", "CXFMT202") ||
        !bad_config("[[style]]", "CXFMT202") ||
        !bad_config("style=42", "CXFMT202")) return 4;
    const auto many = parse_config("exclude=['ok',1,false]\n[style]\nunknown=0\ncolumn-limit=19");
    if (many.ok || many.diagnostics.size() != 4) return 5;
    const auto syntax = parse_config("generated=true\n\"generated\"=false\n");
    if (syntax.ok || syntax.include_generated || syntax.diagnostics.size() != 1 ||
        syntax.diagnostics[0].code != "CXFMT201" || syntax.diagnostics[0].position.line != 2 ||
        syntax.diagnostics[0].range.begin != 15) return 6;
    const auto point = parse_config("\xef\xbb\xbf\"\xce\xb1\" = 7\r\n");
    if (point.ok || point.diagnostics.size() != 1 || point.diagnostics[0].code != "CXFMT202" ||
        point.diagnostics[0].position.line != 1 || point.diagnostics[0].position.column != 8 ||
        point.diagnostics[0].range.begin != 10 || point.diagnostics[0].range.end != 10) return 7;
    const auto formatted = format("stamp=1979-05-27 07:32:00Z\r\nf=[inf,-nan,1.0]\r\n", Language::toml);
    if (!formatted.ok || formatted.text != "stamp = 1979-05-27 07:32:00Z\r\nf = [inf, -nan, 1.0]\r\n") return 8;
    const auto again = format(std::string_view(formatted.text.data(), formatted.text.size()), Language::toml);
    if (!again.ok || !again.edits.empty() || again.text != formatted.text) return 9;
    const auto invalid = format("a=1\r\nb={ x=1, }\r\n", Language::toml);
    if (invalid.ok || !invalid.edits.empty() || invalid.text != "a=1\r\nb={ x=1, }\r\n" ||
        invalid.diagnostics.size() != 1 || invalid.diagnostics[0].code != "CXFMT201" ||
        invalid.diagnostics[0].position.line != 2 || invalid.diagnostics[0].position.column != 10) return 10;
    const auto direct = format("int values[]{1,2,3};", Language::cpp, style);
    if (!direct.ok || direct.text.find("{1, 2, 3}") == std::string::npos) return 11;
    const auto copy = format("int values[]={1,2,3};", Language::cpp, style);
    if (!copy.ok || copy.text.find("{ 1, 2, 3 }") == std::string::npos) return 12;
    const std::string_view mixed =
        "\xef\xbb\xbf[one . \"\xce\xb1\" . 'two.three']\r\n"
        "cfg={a . \"b.c\"=1.25,\"d\".e={flag=true, items=[1,2]},s='  # {,}  '} # keep\r\n"
        "# cxfmt: off\r\nraw =   { a =1, b='  x  ' }\r\n# cxfmt: on\r\n";
    const auto inline_result = format(mixed, Language::toml);
    if (!inline_result.ok || inline_result.text !=
        "\xef\xbb\xbf[one.\"\xce\xb1\".'two.three']\r\n"
        "cfg = { a.\"b.c\" = 1.25, \"d\".e = { flag = true, items = [1, 2] }, s = '  # {,}  ' }  # keep\r\n"
        "# cxfmt: off\r\nraw =   { a =1, b='  x  ' }\r\n# cxfmt: on\r\n") return 13;
    if (apply_edits(mixed, inline_result.edits) != inline_result.text) return 14;
    const auto stable = format(std::string_view(inline_result.text.data(), inline_result.text.size()), Language::toml);
    if (!stable.ok || !stable.edits.empty() || stable.text != inline_result.text) return 15;
    if (!bad_config("style={columnLimit=80,}", "CXFMT201") ||
        !bad_config("style={x={a=1},x.b=2}", "CXFMT201") ||
        !bad_config("style={columnLimit=80,\nuseTabs=true}", "CXFMT201") ||
        !bad_config("style={columnLimit=1e309}", "CXFMT201")) return 16;
    const auto too_deep = "x=" + std::string(257, '[') + "0" + std::string(257, ']');
    const auto refused = format(std::string_view(too_deep.data(), too_deep.size()), Language::toml);
    if (refused.ok || refused.text != too_deep || !refused.edits.empty() ||
        refused.diagnostics.size() != 1 || refused.diagnostics[0].code != "CXFMT201" ||
        refused.diagnostics[0].message != "TOML document exceeds parser limits") return 17;
    const std::string_view quotes = "x=\"\"\"a\"\"\"\"\ny=\"\"\"b\"\"\"\"\"\nz=1\n";
    const auto quoted = format(quotes, Language::toml);
    if (!quoted.ok || quoted.text != "x = \"\"\"a\"\"\"\"\ny = \"\"\"b\"\"\"\"\"\nz = 1\n" ||
        apply_edits(quotes, quoted.edits) != quoted.text) return 18;
    return 0;
}
