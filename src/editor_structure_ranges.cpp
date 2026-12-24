// SPDX-License-Identifier: Apache-2.0
#include "editor_structure_ranges.hpp"
#include "editor_current.hpp"
#include "cxlint.hpp"

#include <algorithm>
#include <cstddef>
#include <limits>
#include <string_view>
#include <vector>

namespace cx::editor {
namespace {

constexpr std::size_t max_folding_ranges = 4096;
constexpr std::size_t max_selection_depth = 32;

struct Span {
    std::size_t begin;
    std::size_t end;
};

struct Scope {
    Span span;
    char opener;
};

struct Structure {
    std::vector<Span> scopes;
    std::vector<Span> comments;
};

bool opening(char c) noexcept {
    return c == '{' || c == '[' || c == '(';
}

bool matching(char open, char close) noexcept {
    return (open == '{' && close == '}') ||
           (open == '[' && close == ']') ||
           (open == '(' && close == ')');
}

Structure collect_structure(const std::vector<lint::Token>& tokens) {
    Structure result;
    std::vector<Scope> stack;
    for (const auto& token : tokens) {
        const Span span{token.offset, token.offset + token.text.size()};
        if (token.kind == lint::TokenKind::comment) {
            if (token.text.starts_with("/*")) result.comments.push_back(span);
            continue;
        }
        if (token.kind != lint::TokenKind::punctuation || token.text.size() != 1)
            continue;
        const char c = token.text.front();
        if (opening(c)) {
            stack.push_back({span, c});
        } else if (c == '}' || c == ']' || c == ')') {
            if (!stack.empty() && matching(stack.back().opener, c)) {
                const auto start = stack.back().span.begin;
                stack.pop_back();
                result.scopes.push_back({start, span.end});
            } else {
                // A mismatched closer makes every pending opener ambiguous.
                stack.clear();
            }
        }
    }
    // Unclosed openers never produce ranges. Completed inner scopes remain valid.
    return result;
}

bool strictly_contains(Span outer, Span inner) noexcept {
    return outer.begin <= inner.begin && inner.end <= outer.end &&
           (outer.begin < inner.begin || inner.end < outer.end);
}

bool encloses_cursor(Span span, std::size_t cursor) noexcept {
    return span.begin < cursor && cursor < span.end;
}

Json source_range(const string& text, Span span) {
    return {{"start", offset_position(text, span.begin)},
            {"end", offset_position(text, span.end)}};
}

const string& document_text(const Session& session, const Json& params) {
    string uri;
    const auto& doc = current_editor_document(session, params, uri);
    return doc.at("text").get_ref<const string&>();
}

void require_coordinate(const Json& position, const char* field) {
    if (!position.contains(field)) throw RpcFault(-32602, "Invalid selection position");
    const auto& value = position.at(field);
    if (!value.is_number_integer() ||
        (value.is_number_unsigned()
            ? value.get<std::uint64_t>() > static_cast<std::uint64_t>(std::numeric_limits<int>::max())
            : value.get<std::int64_t>() < 0 || value.get<std::int64_t>() > std::numeric_limits<int>::max()))
        throw RpcFault(-32602, "Invalid selection position");
}

std::size_t selection_offset(const string& text, const Json& position) {
    if (!position.is_object()) throw RpcFault(-32602, "Invalid selection position");
    require_coordinate(position, "line");
    require_coordinate(position, "character");
    return position_offset(text, position);
}

// Line spans exclude line endings, including both bytes of CRLF.
struct Lines {
    std::vector<Span> spans;
    explicit Lines(const string& text) {
        std::size_t begin = 0;
        std::size_t i = 0;
        while (i < text.size()) {
            if (text[i] != '\r' && text[i] != '\n') {
                ++i;
                continue;
            }
            spans.push_back({begin, i});
            if (text[i] == '\r' && i + 1 < text.size() && text[i + 1] == '\n') ++i;
            begin = ++i;
        }
        spans.push_back({begin, text.size()});
    }
    Span at(std::size_t offset) const {
        const auto it = std::upper_bound(spans.begin(), spans.end(), offset,
            [](std::size_t value, Span span) { return value < span.begin; });
        return it == spans.begin() ? spans.front() : *std::prev(it);
    }
};

struct Fold {
    Span span;
    bool comment;
};

void add_fold(const string& text, Span span, bool comment, std::vector<Fold>& folds) {
    const auto start = offset_position(text, span.begin);
    const auto end = offset_position(text, span.end);
    if (start.at("line") != end.at("line")) folds.push_back({span, comment});
}

} // namespace

Json structural_folding_ranges(Session& session, const Json& params) {
    const auto& text = document_text(session, params);
    const auto lexed = lint::lex(text);
    const auto structure = collect_structure(lexed.tokens);
    std::vector<Fold> folds;
    for (const auto span : structure.scopes) {
        if (text[span.begin] == '{') add_fold(text, span, false, folds);
    }
    for (const auto span : structure.comments) add_fold(text, span, true, folds);
    std::sort(folds.begin(), folds.end(), [](const Fold& a, const Fold& b) {
        if (a.span.begin != b.span.begin) return a.span.begin < b.span.begin;
        return a.span.end > b.span.end;
    });
    Json result = Json::array();
    for (const auto& fold : folds) {
        if (result.size() == max_folding_ranges) break;
        const auto start = offset_position(text, fold.span.begin);
        const auto end = offset_position(text, fold.span.end);
        Json item{{"startLine", start.at("line")}, {"startCharacter", start.at("character")},
                  {"endLine", end.at("line")}, {"endCharacter", end.at("character")}};
        if (fold.comment) item["kind"] = "comment";
        result.push_back(std::move(item));
    }
    return result;
}

Json structural_selection_ranges(Session& session, const Json& params) {
    const auto& text = document_text(session, params);
    if (!params.contains("positions") || !params.at("positions").is_array())
        throw RpcFault(-32602, "Selection positions must be an array");

    // Resolve every position before producing any result.
    std::vector<std::size_t> offsets;
    offsets.reserve(params.at("positions").size());
    for (const auto& position : params.at("positions"))
        offsets.push_back(selection_offset(text, position));
    if (offsets.empty()) return Json::array();

    const auto lexed = lint::lex(text);
    const auto structure = collect_structure(lexed.tokens);
    const Lines lines(text);
    Json result = Json::array();
    for (const auto cursor : offsets) {
        std::vector<Span> candidates;
        // Token spelling is opaque for comments, literals and directives.
        const auto token = std::upper_bound(lexed.tokens.begin(), lexed.tokens.end(), cursor,
            [](std::size_t value, const lint::Token& t) { return value < t.offset; });
        if (token != lexed.tokens.begin()) {
            const auto& t = *std::prev(token);
            const Span span{t.offset, t.offset + t.text.size()};
            if (encloses_cursor(span, cursor)) candidates.push_back(span);
        }
        for (const auto span : structure.scopes)
            if (encloses_cursor(span, cursor)) candidates.push_back(span);
        const auto line = lines.at(cursor);
        if (encloses_cursor(line, cursor)) candidates.push_back(line);
        const Span document{0, text.size()};
        if (encloses_cursor(document, cursor)) candidates.push_back(document);

        std::sort(candidates.begin(), candidates.end(), [](Span a, Span b) {
            const auto a_size = a.end - a.begin;
            const auto b_size = b.end - b.begin;
            if (a_size != b_size) return a_size < b_size;
            return a.begin < b.begin;
        });
        std::vector<Span> chain;
        for (const auto span : candidates) {
            if (chain.empty() || strictly_contains(span, chain.back())) {
                chain.push_back(span);
                if (chain.size() == max_selection_depth) break;
            }
        }
        // LSP requires one selection range even at an empty document or boundary.
        if (chain.empty()) chain.push_back({cursor, cursor});
        Json selection;
        for (auto it = chain.rbegin(); it != chain.rend(); ++it) {
            Json next{{"range", source_range(text, *it)}};
            if (!selection.is_null()) next["parent"] = std::move(selection);
            selection = std::move(next);
        }
        result.push_back(std::move(selection));
    }
    return result;
}

} // namespace cx::editor
