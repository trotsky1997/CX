// SPDX-License-Identifier: Apache-2.0
#include "../src/cxfmt_preprocessor_layout.hpp"

#include <algorithm>
#include <cassert>
#include <string>

namespace {
using namespace cx::fmt;

std::string apply_planned(const std::string& source, const std::vector<Edit>& edits) {
    std::string result;
    std::size_t p = 0;
    for (const auto& edit : edits) {
        assert(p <= edit.range.begin && edit.range.begin <= edit.range.end);
        assert(edit.range.end <= source.size());
        result.append(source, p, edit.range.begin - p);
        result += edit.replacement;
        p = edit.range.end;
    }
    result.append(source, p, source.size() - p);
    return result;
}

std::string formatted(const std::string& source, const Style& style = {}) {
    return apply_planned(source, plan_preprocessor_layout(source, Language::cpp, style));
}

void nesting() {
    const std::string source = "#if A\n#ifdef B\n#else\n#endif\n#elif C\n#endif\n";
    const std::string expected = "#if A\n    #ifdef B\n    #else\n    #endif\n#elif C\n#endif\n";
    assert(formatted(source) == expected);
    assert(plan_preprocessor_layout(expected, Language::cpp).empty());
    assert(plan_preprocessor_layout(source, Language::json).empty());
}

void macros() {
    const std::string source = "#if X\r\n#define SUM(a, b) \\\r\n  ((a) + \\\r\n (b))\r\n#endif\r\n";
    const std::string expected = "#if X\r\n    #define SUM(a, b) \\\r\n        ((a) + \\\r\n        (b))\r\n#endif\r\n";
    assert(formatted(source) == expected);
    assert(formatted(expected) == expected);
    const std::string sensitive = "#if X\n#define STR(x) \\\n  #x\n#define JOIN(a,b) \\\n  a ## b\n#endif\n";
    const std::string safe = "#if X\n    #define STR(x) \\\n  #x\n    #define JOIN(a,b) \\\n  a ## b\n#endif\n";
    assert(formatted(sensitive) == safe);
    const std::string joined = "#define M a\\\nb\n";
    assert(formatted(joined) == joined);
    const std::string comment = "#define M \\\n  x /* keep */\n";
    assert(formatted(comment) == comment);
}

void literals() {
    const std::string source = "#if A\nauto s = u8R\"tag(\n#if FAKE\n#endif\n)tag\";\n"
                               "/*\n#endif\n*/\nconst char* t = \"#else\";\n#define X 1\n#endif\n";
    const std::string expected = "#if A\nauto s = u8R\"tag(\n#if FAKE\n#endif\n)tag\";\n"
                                 "/*\n#endif\n*/\nconst char* t = \"#else\";\n    #define X 1\n#endif\n";
    assert(formatted(source) == expected);
}

void resources_and_alternate_directives() {
    const std::string source = "\xef\xbb\xbf%:if RESOURCE\r\n"
        "#embed \"a file.bin\" limit(2) prefix( 3, ) suffix(, 5) /* comment */\r\n"
        "%:embed <asset.dat> if_empty(0) \\\r\n"
        "  gnu::base64()\r\n"
        "%:else\r\n"
        "%:embed \"other.bin\" limit(1)\r\n"
        "%:endif\r\n";
    const std::string expected = "\xef\xbb\xbf%:if RESOURCE\r\n"
        "    #embed \"a file.bin\" limit(2) prefix( 3, ) suffix(, 5) /* comment */\r\n"
        "    %:embed <asset.dat> if_empty(0) \\\r\n"
        "  gnu::base64()\r\n"
        "%:else\r\n"
        "    %:embed \"other.bin\" limit(1)\r\n"
        "%:endif\r\n";
    assert(formatted(source) == expected);
    const auto actual = format(source, Language::cpp);
    assert(actual.ok && actual.text == expected);
    const auto resource = source.find("#embed");
    const auto ranged = plan_preprocessor_layout(source, Language::c, {}, ByteRange{resource, resource});
    assert(ranged.size() == 1 && ranged.front().replacement == "    ");
    const std::string comments = "#/* opening */if A\n%: /* c */embed <res> prefix(1,)\n#/**/endif\n";
    assert(formatted(comments) == "#/* opening */if A\n    %: /* c */embed <res> prefix(1,)\n#/**/endif\n");
    assert(format("#/**/if A\n(\n#/**/else\n[\n#/**/endif\n", Language::cpp).ok);
    const std::string classic = "%:if A\r%:embed \"payload\"\r%:endif\r";
    assert(formatted(classic) == "%:if A\r    %:embed \"payload\"\r%:endif\r");
}

void ranges_and_style() {
    const std::string source = "#if A\n  #define X 1\n#endif\n";
    const auto begin = source.find("  #define");
    assert(plan_preprocessor_layout(source, Language::c, {}, ByteRange{begin + 1, source.size()}).empty());
    const auto edits = plan_preprocessor_layout(source, Language::c, {}, ByteRange{begin, begin + 2});
    assert(edits.size() == 1);
    assert(edits[0].range.begin == begin && edits[0].range.end == begin + 2);
    assert(plan_preprocessor_layout(source, Language::cpp, {}, ByteRange{5, 2}).empty());
    Style style;
    style.use_tabs = true;
    style.indent_width = 2;
    style.continuation_indent = 2;
    const std::string macro = "#if A\n#define X \\\n  1\n#endif\n";
    assert(formatted(macro, style) == "#if A\n\t#define X \\\n\t\t1\n#endif\n");
}
} // namespace

int main() {
    nesting();
    macros();
    literals();
    resources_and_alternate_directives();
    ranges_and_style();
    const std::string ordinary = "#if A\n#define X 1\n#endif\n";
    const auto result = format(ordinary, Language::cpp);
    assert(result.ok && result.text == "#if A\n    #define X 1\n#endif\n");
    assert(apply_edits(ordinary, result.edits) == result.text);
    const auto again = format(result.text, Language::cpp);
    assert(again.ok && again.text == result.text);
}
