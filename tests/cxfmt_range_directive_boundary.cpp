// SPDX-License-Identifier: Apache-2.0
#include "cxfmt.hpp"
#include <cassert>
#include <string>
int main() {
    using namespace cx::fmt;
    const std::string text = "#if A\n#define X 1\n#define Y 2\n#endif\n";
    const auto x = text.find("#define X");
    const auto y = text.find("#define Y");
    const auto first = format(text, Language::cpp, {}, ByteRange{0,1});
    assert(first.ok && first.effective_range && first.effective_range->end == x);
    assert(first.edits.empty() && first.text == text);
    const auto selected = format(text, Language::cpp, {}, ByteRange{x,x+1});
    assert(selected.ok && selected.effective_range && selected.effective_range->begin == x && selected.effective_range->end == y);
    assert(selected.text == "#if A\n    #define X 1\n#define Y 2\n#endif\n");
    assert(apply_edits(text, selected.edits) == selected.text);
    for (const auto& edit : selected.edits)
        assert(edit.range.begin >= x && edit.range.begin < y && edit.range.end <= y);
    const auto again = format(selected.text, Language::cpp, {}, ByteRange{x,x+1});
    assert(again.ok && again.edits.empty());
    const auto full = format(text, Language::cpp);
    assert(full.ok && full.text == "#if A\n    #define X 1\n    #define Y 2\n#endif\n");
}
