// SPDX-License-Identifier: Apache-2.0
#include "cxfmt_includes.hpp"
#include <algorithm>
#include <string>
#include <string_view>
#include <utility>
#include <vector>

namespace cx::fmt {
namespace {
struct Line {
    std::size_t begin, end, content_end;
    bool include = false, system = false;
    std::string_view key;
};

Line classify(std::string_view source, std::size_t begin, std::size_t end) {
    auto content_end = end;
    if (content_end > begin && source[content_end - 1] == '\n') --content_end;
    if (content_end > begin && source[content_end - 1] == '\r') --content_end;
    Line line{begin, end, content_end};
    auto text = source.substr(begin, content_end - begin);
    std::size_t i = 0;
    while (i < text.size() && (text[i] == ' ' || text[i] == '\t')) ++i;
    if (i == text.size() || text[i++] != '#') return line;
    while (i < text.size() && (text[i] == ' ' || text[i] == '\t')) ++i;
    constexpr std::string_view word = "include";
    if (text.substr(i, word.size()) != word) return line;
    i += word.size();
    if (i < text.size() && (text[i] == '_' || (text[i] >= 'a' && text[i] <= 'z') ||
                            (text[i] >= 'A' && text[i] <= 'Z') || (text[i] >= '0' && text[i] <= '9'))) return line;
    while (i < text.size() && (text[i] == ' ' || text[i] == '\t')) ++i;
    if (i == text.size() || (text[i] != '<' && text[i] != '"')) return line;
    const char close = text[i] == '<' ? '>' : '"';
    const auto open = i++;
    const auto finish = text.find(close, i);
    if (finish == std::string_view::npos || finish == i) return line;
    // Accept only a literal header name followed by whitespace. This excludes
    // trailing comments, tokens, macro operands and escaped/newline spellings.
    for (auto p = i; p < finish; ++p)
        if (text[p] == '\\' || text[p] == '\r' || text[p] == '\n') return line;
    i = finish + 1;
    while (i < text.size() && (text[i] == ' ' || text[i] == '\t')) ++i;
    if (i != text.size()) return line;
    line.include = true;
    line.system = text[open] == '<';
    line.key = text.substr(open + 1, finish - open - 1);
    return line;
}

bool less_include(const Line& a, const Line& b) {
    if (a.system != b.system) return a.system; // system headers precede local headers
    return a.key < b.key;
}
} // namespace

IncludeSortResult plan_include_sort(std::string_view source, std::optional<ByteRange> range) {
    IncludeSortResult result;
    if (range && (range->begin > range->end || range->end > source.size())) return result;

    std::vector<Line> lines;
    for (std::size_t begin = 0; begin < source.size();) {
        const auto lf = source.find('\n', begin);
        const auto end = lf == std::string_view::npos ? source.size() : lf + 1;
        lines.push_back(classify(source, begin, end));
        begin = end;
    }

    for (std::size_t i = 0; i < lines.size();) {
        if (!lines[i].include) { ++i; continue; }
        auto last = i + 1;
        while (last < lines.size() && lines[last].include) ++last;
        const auto begin = lines[i].begin, end = lines[last - 1].end;
        if (range && (begin < range->begin || end > range->end)) { i = last; continue; }
        std::vector<Line> ordered(lines.begin() + static_cast<std::ptrdiff_t>(i),
                                  lines.begin() + static_cast<std::ptrdiff_t>(last));
        std::stable_sort(ordered.begin(), ordered.end(), less_include);
        std::string replacement;
        replacement.reserve(end - begin);
        for (const auto& line : ordered)
            replacement.append(source.substr(line.begin, line.end - line.begin));
        if (replacement != source.substr(begin, end - begin))
            result.edits.push_back({{begin, end}, std::move(replacement)});
        i = last;
    }
    return result;
}
} // namespace cx::fmt
