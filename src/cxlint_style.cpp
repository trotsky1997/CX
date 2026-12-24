#include "cxlint.hpp"

#include <algorithm>
#include <string>
#include <string_view>
#include <vector>

namespace cx::lint {
namespace {

bool is_opaque(TokenKind kind) noexcept {
    return kind == TokenKind::directive || kind == TokenKind::comment ||
           kind == TokenKind::literal;
}

bool contains_offset(const std::vector<std::pair<std::size_t, std::size_t>>& ranges,
                     std::size_t offset) noexcept {
    const auto it = std::upper_bound(
        ranges.begin(), ranges.end(), offset,
        [](std::size_t value, const auto& range) { return value < range.first; });
    if (it == ranges.begin()) {
        return false;
    }
    const auto& range = *std::prev(it);
    return offset >= range.first && offset < range.second;
}

bool overlaps_opaque(const std::vector<std::pair<std::size_t, std::size_t>>& ranges,
                     std::size_t begin, std::size_t end) noexcept {
    const auto it = std::lower_bound(
        ranges.begin(), ranges.end(), begin,
        [](const auto& range, std::size_t value) { return range.second <= value; });
    return it != ranges.end() && it->first < end;
}

} // namespace

void style_rules(std::string_view source, std::span<const Token> tokens,
                 std::vector<Finding>& output) {
    std::vector<std::pair<std::size_t, std::size_t>> opaque;
    opaque.reserve(tokens.size());
    for (const Token& token : tokens) {
        if (!is_opaque(token.kind) || token.offset >= source.size()) {
            continue;
        }
        const std::size_t end = token.text.size() > source.size() - token.offset
                                    ? source.size()
                                    : token.offset + token.text.size();
        if (end > token.offset) {
            opaque.emplace_back(token.offset, end);
        }
    }
    std::sort(opaque.begin(), opaque.end());

    constexpr std::string_view trailing_rule = "cx.style.trailing-whitespace";
    constexpr std::string_view newline_rule = "cx.style.final-newline";
    constexpr std::string_view tabs_rule = "cx.style.tabs-indent";

    bool previous_line_spliced = false;
    std::size_t line_start = 0;
    while (line_start < source.size()) {
        const std::size_t newline = source.find('\n', line_start);
        const std::size_t line_end = newline == std::string_view::npos ? source.size() : newline;
        const std::size_t content_end = line_end > line_start && source[line_end - 1] == '\r'
                                            ? line_end - 1
                                            : line_end;

        std::size_t first_non_indent = line_start;
        while (first_non_indent < content_end &&
               (source[first_non_indent] == ' ' || source[first_non_indent] == '\t')) {
            ++first_non_indent;
        }

        for (std::size_t pos = line_start; pos < first_non_indent; ++pos) {
            if (source[pos] == '\t' && !contains_offset(opaque, pos)) {
                output.push_back(Finding{
                    std::string(tabs_rule), "tab used for indentation", Severity::warning,
                    pos, 1, std::nullopt});
            }
        }

        std::size_t tail = content_end;
        while (tail > line_start && (source[tail - 1] == ' ' || source[tail - 1] == '\t')) {
            --tail;
        }
        if (tail < content_end && !previous_line_spliced &&
            !overlaps_opaque(opaque, tail, content_end)) {
            // A backslash adjacent to the trailing space is treated conservatively as
            // intentional continuation-related spelling and is never rewritten.
            const bool follows_backslash = tail > line_start && source[tail - 1] == '\\';
            if (!follows_backslash) {
                output.push_back(Finding{
                    std::string(trailing_rule), "trailing whitespace", Severity::warning,
                    tail, content_end - tail,
                    Edit{tail, content_end - tail, {}}});
            }
        }

        bool spliced = content_end > line_start && source[content_end - 1] == '\\';
        // Backslash inside an opaque token is not a safe basis for source edits.
        if (spliced && contains_offset(opaque, content_end - 1)) {
            spliced = true;
        }
        previous_line_spliced = spliced;
        if (newline == std::string_view::npos) {
            break;
        }
        line_start = newline + 1;
    }

    if (!source.empty() && source.back() != '\n') {
        bool ends_in_opaque = false;
        for (const auto& range : opaque) {
            if (range.second == source.size()) {
                ends_in_opaque = true;
                break;
            }
        }
        const std::size_t last_line_start = source.rfind('\n') == std::string_view::npos
                                                ? 0
                                                : source.rfind('\n') + 1;
        const bool ends_with_backslash = source.back() == '\\';
        if (!ends_in_opaque && !ends_with_backslash) {
            const bool use_crlf = source.find("\r\n") != std::string_view::npos;
            output.push_back(Finding{
                std::string(newline_rule), "file does not end with a newline", Severity::warning,
                source.size(), 0, Edit{source.size(), 0, use_crlf ? "\r\n" : "\n"}});
        }
        (void)last_line_start;
    }
}

} // namespace cx::lint
