// SPDX-License-Identifier: Apache-2.0
#include "editor_selection_ranges.hpp"
#include "editor_current.hpp"
#include "cxlint.hpp"

#include <algorithm>
#include <cstdint>
#include <limits>
#include <vector>

namespace cx::editor {
namespace {

struct Span {
    std::size_t begin;
    std::size_t end;
};

bool contains(Span outer, Span inner) {
    return outer.begin <= inner.begin && inner.end <= outer.end;
}

bool at_cursor(Span span, std::size_t cursor) {
    return span.begin <= cursor && cursor <= span.end;
}

Json range_for(const string& source, Span span) {
    return {{"start", offset_position(source, span.begin)},
            {"end", offset_position(source, span.end)}};
}

void validate_coordinate(const Json& position, const char* name) {
    if (!position.contains(name)) throw RpcFault(-32602, "Invalid selection position");
    const auto& value = position.at(name);
    if (!value.is_number_integer()) throw RpcFault(-32602, "Invalid selection position");
    if (value.is_number_unsigned()) {
        if (value.get<std::uint64_t>() > static_cast<std::uint64_t>(std::numeric_limits<int>::max()))
            throw RpcFault(-32602, "Invalid selection position");
    } else {
        const auto n = value.get<std::int64_t>();
        if (n < 0 || n > std::numeric_limits<int>::max())
            throw RpcFault(-32602, "Invalid selection position");
    }
}

bool word_byte(unsigned char c) {
    return (c >= 'a' && c <= 'z') || (c >= 'A' && c <= 'Z') ||
           (c >= '0' && c <= '9') || c == '_' || c >= 0x80;
}

Span word_at(const string& source, std::size_t cursor) {
    std::size_t probe = cursor;
    if (probe == source.size() || !word_byte(static_cast<unsigned char>(source[probe]))) {
        if (probe == 0 || !word_byte(static_cast<unsigned char>(source[probe - 1])))
            return {cursor, cursor};
        --probe;
    }
    std::size_t begin = probe, end = probe + 1;
    while (begin > 0 && word_byte(static_cast<unsigned char>(source[begin - 1]))) --begin;
    while (end < source.size() && word_byte(static_cast<unsigned char>(source[end]))) ++end;
    return {begin, end};
}

std::vector<Span> line_spans(const string& source) {
    std::vector<Span> lines;
    std::size_t begin = 0;
    for (std::size_t i = 0; i < source.size(); ++i) {
        if (source[i] != '\r' && source[i] != '\n') continue;
        lines.push_back({begin, i});
        if (source[i] == '\r' && i + 1 < source.size() && source[i + 1] == '\n') ++i;
        begin = i + 1;
    }
    lines.push_back({begin, source.size()});
    return lines;
}

bool matches(char open, char close) {
    return (open == '{' && close == '}') || (open == '[' && close == ']') ||
           (open == '(' && close == ')');
}

std::vector<Span> block_spans(const string& source) {
    struct Open { std::size_t offset; char delimiter; };
    std::vector<Open> stack;
    std::vector<Span> blocks;
    // The lexer keeps comments and literals opaque. Token text may reference source.
    const auto lexed = lint::lex(source);
    for (const auto& token : lexed.tokens) {
        if (token.kind != lint::TokenKind::punctuation || token.text.size() != 1) continue;
        const char c = token.text.front();
        if (c == '{' || c == '[' || c == '(') {
            stack.push_back({token.offset, c});
        } else if (c == '}' || c == ']' || c == ')') {
            if (stack.empty() || !matches(stack.back().delimiter, c)) {
                stack.clear();
                continue;
            }
            blocks.push_back({stack.back().offset, token.offset + token.text.size()});
            stack.pop_back();
        }
    }
    return blocks;
}

} // namespace

Json selection_ranges(const string& source, const Json& positions) {
    // Own the text throughout lexing and range construction.
    const string text = source;
    if (!positions.is_array()) throw RpcFault(-32602, "Selection positions must be an array");
    std::vector<std::size_t> offsets;
    offsets.reserve(positions.size());
    for (const auto& position : positions) {
        if (!position.is_object()) throw RpcFault(-32602, "Invalid selection position");
        validate_coordinate(position, "line");
        validate_coordinate(position, "character");
        offsets.push_back(position_offset(text, position));
    }
    Json result = Json::array();
    if (offsets.empty()) return result;
    const auto lines = line_spans(text);
    const auto blocks = block_spans(text);
    const Span document{0, text.size()};
    for (const auto cursor : offsets) {
        std::vector<Span> candidates;
        const auto word = word_at(text, cursor);
        if (word.begin != word.end) candidates.push_back(word);
        else candidates.push_back({cursor, cursor});
        const auto line = std::upper_bound(lines.begin(), lines.end(), cursor,
            [](std::size_t offset, Span span) { return offset < span.begin; });
        if (line != lines.begin() && at_cursor(*std::prev(line), cursor))
            candidates.push_back(*std::prev(line));
        for (const auto block : blocks)
            if (at_cursor(block, cursor)) candidates.push_back(block);
        candidates.push_back(document);
        std::sort(candidates.begin(), candidates.end(), [](Span a, Span b) {
            const auto as = a.end - a.begin, bs = b.end - b.begin;
            return as != bs ? as < bs : a.begin < b.begin;
        });
        std::vector<Span> chain;
        for (const auto span : candidates) {
            if (chain.empty() || (contains(span, chain.back()) &&
                (span.begin != chain.back().begin || span.end != chain.back().end)))
                chain.push_back(span);
        }
        Json selection = nullptr;
        for (auto it = chain.rbegin(); it != chain.rend(); ++it) {
            Json next{{"range", range_for(text, *it)}};
            if (!selection.is_null()) next["parent"] = std::move(selection);
            selection = std::move(next);
        }
        result.push_back(std::move(selection));
    }
    return result;
}

Json selection_range_request(Session& session, const Json& params) {
    const string text = [&]() {
        string uri;
        const auto& document = current_editor_document(session, params, uri);
        return document.at("text").get<string>();
    }();
    if (!params.contains("positions")) throw RpcFault(-32602, "Selection positions must be an array");
    return selection_ranges(text, params.at("positions"));
}

} // namespace cx::editor
