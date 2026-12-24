// SPDX-License-Identifier: Apache-2.0
#include "cxfmt.hpp"
#include "cxfmt_json.hpp"
#include <cassert>
#include <string>
int main() {
    using namespace cx::fmt;
    assert(language_for_path("manifest.JSON") == Language::json);
    assert(language_name(Language::json) == "json");
    assert(json_detail::capabilities().at("languages").contains("json"));
    const std::string before = R"({"z":-0.00e+02,"a":[true,null,{"s":"\uD83D\uDCA1 and \\ path"}]})";
    Style style; style.indent_width = 2;
    const auto formatted = format(before, Language::json, style);
    const std::string expected = "{\n  \"z\": -0.00e+02,\n  \"a\": [\n    true,\n    null,\n    {\n      \"s\": \"\\uD83D\\uDCA1 and \\\\ path\"\n    }\n  ]\n}\n";
    assert(formatted.ok && formatted.text == expected && !formatted.edits.empty());
    assert(apply_edits(before, formatted.edits) == formatted.text);
    // Large numbers, order, escape spelling and duplicates are lexemes, not
    // a host JSON value conversion or key sorting operation.
    const auto opaque = format("{\"k\":123456789012345678901234567890,\"k\":1e999}", Language::json);
    assert(opaque.ok && opaque.text.find("123456789012345678901234567890") != std::string::npos && opaque.text.find("1e999") != std::string::npos);
    const std::string malformed = "{\"x\":[1,]}";
    const auto failed = format(malformed, Language::json);
    assert(!failed.ok && failed.text == malformed && failed.edits.empty());
    assert(failed.diagnostics.size() == 1 && failed.diagnostics[0].code == "json.syntax");
    assert(failed.diagnostics[0].range.begin == malformed.find(']'));
    const std::string multiline = "{\n  \"x\" : [1,2],\n  \"y\" : 3\n}\n";
    const auto begin = multiline.find("  \"x\"");
    const auto end = multiline.find('\n', begin) + 1;
    const auto ranged = format(multiline, Language::json, style, ByteRange{begin, end});
    assert(ranged.ok);
    for (const auto& edit : ranged.edits) assert(edit.range.begin >= begin && edit.range.end <= end);
    assert(ranged.text.find("  \"y\" : 3") != std::string::npos);
}
