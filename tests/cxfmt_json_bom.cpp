// SPDX-License-Identifier: Apache-2.0
#include "cxfmt.hpp"
#include <cassert>
#include <string>
int main() {
    using namespace cx::fmt;
    const std::string bom = "\xef\xbb\xbf";
    const std::string text = bom + " { \"x\":1 }";
    const auto formatted = format(text, Language::json);
    assert(formatted.ok && formatted.text == bom + "{\n    \"x\": 1\n}\n");
    assert(apply_edits(text, formatted.edits) == formatted.text);
    for (const auto& edit : formatted.edits) assert(edit.range.begin >= bom.size());
    assert(format(formatted.text, Language::json).edits.empty());
    const auto ordinary = format("{\"x\":1}", Language::json);
    assert(ordinary.ok && !ordinary.text.starts_with(bom));
    const std::string embedded = "{\"x\":" + bom + "1}";
    const auto invalid = format(embedded, Language::json);
    assert(!invalid.ok && invalid.text == embedded && invalid.edits.empty());
    const auto empty = format(bom, Language::json);
    assert(!empty.ok && empty.text == bom && empty.edits.empty());
}
