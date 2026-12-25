// SPDX-License-Identifier: Apache-2.0
#include "cxfmt_range_edits.hpp"
#include <cassert>
#include <string>
int main() {
    using namespace cx::fmt;
    const std::string source = "int a=1;\rint b=2;\r\nint c=3;\n";
    const auto start = source.find("int b");
    const auto end = source.find("int c");
    assert(utf16_offset(source, {2,1}) == start);
    assert(utf16_offset(source, {2,99}) == end - 2);
    assert(utf16_offset(source, {3,1}) == end);
    const auto check = [&](const Result& result) {
        assert(result.ok && result.effective_range);
        assert(result.effective_range->begin == start && result.effective_range->end == end);
        assert(result.text.starts_with(source.substr(0,start)));
        assert(result.text.ends_with(source.substr(end)));
        assert(result.text.find("int b = 2;") != std::string::npos);
        for (const auto& edit : result.edits)
            assert(edit.range.begin >= start && edit.range.end <= end);
        assert(apply_edits(source,result.edits)==result.text);
    };
    check(format(source,Language::cpp,{},ByteRange{start+2,start+4}));
    check(format_range_edits(source,Language::cpp,{},Utf16Range{{2,3},{2,5}}));
    check(format(source,Language::cpp,{},ByteRange{end-1,end-1}));
    const std::string lone = "int d=4;\rint e=5;\n";
    const auto at_lf = format(lone, Language::cpp, {}, ByteRange{lone.size()-1,lone.size()-1});
    assert(at_lf.ok && at_lf.effective_range && at_lf.effective_range->begin == lone.find("int e"));
    assert(at_lf.text.starts_with("int d=4;\r"));
    const auto invalid = format_range_edits(source,Language::cpp,{},Utf16Range{{3,1},{2,1}});
    assert(!invalid.ok && invalid.edits.empty() && invalid.text==source);
}
