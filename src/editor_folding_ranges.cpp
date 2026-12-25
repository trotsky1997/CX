// SPDX-License-Identifier: Apache-2.0
#include "editor_folding_ranges.hpp"
#include "editor_current.hpp"
#include "cxlint.hpp"

#include <algorithm>
#include <cctype>
#include <cstddef>
#include <string_view>
#include <set>
#include <tuple>
#include <vector>

namespace cx::editor {
namespace {

constexpr std::size_t max_folding_ranges = 4096;

struct Span {
    std::size_t begin;
    std::size_t end;
};

struct Scope {
    Span span;
    char opener;
};

enum class FoldKind { ordinary, comment, imports, region };

struct Fold {
    Span span;
    FoldKind kind = FoldKind::ordinary;
};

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
};

bool opening(char c) noexcept {
    return c == '{' || c == '[' || c == '(';
}

bool matching(char open, char close) noexcept {
    return (open == '{' && close == '}') ||
           (open == '[' && close == ']') ||
           (open == '(' && close == ')');
}

bool has_line_break(const string& text, Span span) {
    const auto start = offset_position(text, span.begin);
    const auto end = offset_position(text, span.end);
    return start.at("line") != end.at("line");
}

void append_fold(const string& text, Span span, FoldKind kind, std::vector<Fold>& folds) {
    if (span.begin <= span.end && span.end <= text.size() && has_line_break(text, span))
        folds.push_back({span, kind});
}

std::string_view trim_left(std::string_view value) {
    while (!value.empty() && std::isspace(static_cast<unsigned char>(value.front())))
        value.remove_prefix(1);
    return value;
}

std::string_view directive_name(std::string_view directive);

bool import_or_include_line(const string& text, Span span, const std::vector<lint::Token>& tokens) {
    const auto line = trim_left(std::string_view(text).substr(span.begin, span.end - span.begin));
    if (line.empty()) return false;
    const auto first = span.end - line.size();
    auto it = std::lower_bound(tokens.begin(), tokens.end(), first,
        [](const lint::Token& token, std::size_t offset) { return token.offset < offset; });
    if (it == tokens.end() || it->offset != first) return false;
    // Complete leading block comments are lexical separators. Do not cross
    // physical lines or consume comment-contained import spellings.
    while (it != tokens.end() && it->offset < span.end &&
           it->kind == lint::TokenKind::comment && it->text.starts_with("/*") &&
           it->offset + it->text.size() <= span.end)
        ++it;
    if (it == tokens.end() || it->offset >= span.end) return false;
    if (it->kind == lint::TokenKind::directive) {
        const auto name = directive_name(it->text);
        return name == "include" || name == "include_next" || name == "import";
    }
    if (it->kind != lint::TokenKind::identifier) return false;
    auto next = std::next(it);
    const auto skip_comments = [&]() {
        while (next != tokens.end() && next->offset < span.end &&
               next->kind == lint::TokenKind::comment) ++next;
    };
    if (it->text == "import") {
        const auto statement = std::string_view(text).substr(it->offset, span.end - it->offset);
        const bool adjacent_comment = next != tokens.end() && next->kind == lint::TokenKind::comment &&
            next->text.starts_with("/*") && next->offset == it->offset + it->text.size() &&
            next->offset + next->text.size() <= span.end;
        if (!statement.starts_with("import ") && !statement.starts_with("import\t") && !adjacent_comment) return false;
    } else {
        if (it->text != "export") return false;
        skip_comments();
        if (next == tokens.end() || next->offset >= span.end ||
            next->kind != lint::TokenKind::identifier || next->text != "import") return false;
        ++next;
    }
    // import is contextual. Ordinary assignments, calls and other
    // punctuation after an identifier named import are not import blocks.
    skip_comments();
    if (next == tokens.end() || next->offset >= span.end) return false;
    return next->kind == lint::TokenKind::identifier ||
        (next->kind == lint::TokenKind::literal && next->text.starts_with('"')) ||
        (next->kind == lint::TokenKind::punctuation &&
         (next->text == "<" || next->text == ":"));
}

bool blank_line(std::string_view line) {
    line = trim_left(line);
    return line.empty();
}

std::vector<Span> import_blocks(const string& text, const Lines& lines, const std::vector<lint::Token>& tokens) {
    std::vector<Span> result;
    std::size_t i = 0;
    while (i < lines.spans.size()) {
        if (!import_or_include_line(text, lines.spans[i], tokens)) {
            ++i;
            continue;
        }
        const auto first = i;
        std::size_t last_import = i;
        ++i;
        while (i < lines.spans.size()) {
            const auto line = std::string_view(text).substr(
                lines.spans[i].begin, lines.spans[i].end - lines.spans[i].begin);
            if (import_or_include_line(text, lines.spans[i], tokens)) {
                last_import = i++;
                continue;
            }
            // Blank lines are allowed inside a block, but only when followed by
            // another import or include line.
            if (blank_line(line)) {
                std::size_t next = i;
                while (next < lines.spans.size() && blank_line(std::string_view(text).substr(
                           lines.spans[next].begin,
                           lines.spans[next].end - lines.spans[next].begin))) ++next;
                if (next < lines.spans.size() && import_or_include_line(text, lines.spans[next], tokens)) {
                    i = next;
                    last_import = next++;
                    i = next;
                    continue;
                }
            }
            break;
        }
        if (last_import > first)
            result.push_back({lines.spans[first].begin, lines.spans[last_import].end});
        if (i <= last_import) i = last_import + 1;
    }
    return result;
}

void fold_line_comments(const string& text, const Lines& lines,
                        const std::vector<lint::Token>& tokens, std::vector<Fold>& folds) {
    std::optional<Span> run;
    std::size_t last_line = 0;
    const auto flush = [&] {
        if (run) append_fold(text, *run, FoldKind::comment, folds);
        run.reset();
    };
    for (const auto& token : tokens) {
        if (token.kind != lint::TokenKind::comment || !token.text.starts_with("//")) continue;
        const auto line = std::upper_bound(lines.spans.begin(), lines.spans.end(), token.offset,
            [](std::size_t offset, Span span) { return offset < span.begin; });
        if (line == lines.spans.begin()) continue;
        const auto& bounds = *std::prev(line);
        const auto index = static_cast<std::size_t>(std::prev(line) - lines.spans.begin());
        const auto end = token.offset + token.text.size();
        // Only standalone, one-physical-line comments form adjacent blocks.
        // Trailing comments and line-spliced tokens are not grouped.
        if (end > bounds.end || !blank_line(std::string_view(text).substr(bounds.begin, token.offset - bounds.begin))) {
            flush();
            continue;
        }
        if (!run || index != last_line + 1) {
            flush();
            run = Span{token.offset, end};
        } else run->end = end;
        last_line = index;
    }
    flush();
}

std::string_view directive_name(std::string_view directive) {
    directive = trim_left(directive);
    if (!directive.starts_with('#')) return {};
    directive = trim_left(directive.substr(1));
    std::size_t size = 0;
    while (size < directive.size()) {
        const auto c = static_cast<unsigned char>(directive[size]);
        if (!std::isalnum(c) && c != '_') break;
        ++size;
    }
    return directive.substr(0, size);
}

std::string_view pragma_region_word(std::string_view directive) {
    directive = trim_left(directive);
    if (!directive.starts_with('#')) return {};
    directive = trim_left(directive.substr(1));
    if (!directive.starts_with("pragma") || directive.size() <= 6 ||
        !std::isspace(static_cast<unsigned char>(directive[6]))) return {};
    directive = trim_left(directive.substr(6));
    const auto end = directive.find_first_of(" \t\r\n\v\f");
    const auto word = directive.substr(0, end);
    return word == "region" || word == "endregion" ? word : std::string_view{};
}

const Json* folding_capabilities(const Session& session) {
    const auto& caps = session.client_capabilities;
    if (!caps.is_object() || !caps.contains("textDocument")) return nullptr;
    const auto& text_document = caps.at("textDocument");
    if (!text_document.is_object() || !text_document.contains("foldingRange")) return nullptr;
    const auto& folding = text_document.at("foldingRange");
    return folding.is_object() ? &folding : nullptr;
}

bool line_folding_only(const Session& session) {
    const auto* folding = folding_capabilities(session);
    return folding && folding->contains("lineFoldingOnly") && folding->at("lineFoldingOnly") == true;
}

std::size_t folding_limit(const Session& session) {
    const auto* folding = folding_capabilities(session);
    if (!folding || !folding->contains("rangeLimit")) return max_folding_ranges;
    const auto& limit = folding->at("rangeLimit");
    if (!limit.is_number_integer() || (!limit.is_number_unsigned() && limit.get<std::int64_t>() < 0))
        return max_folding_ranges;
    return static_cast<std::size_t>((std::min)(limit.get<std::uint64_t>(),
        static_cast<std::uint64_t>(max_folding_ranges)));
}

} // namespace

Json folding_ranges(Session& session, const Json& params) {
    string uri;
    const auto& document = current_editor_document(session, params, uri);
    const auto& text = document.at("text").get_ref<const string&>();
    const auto lexed = lint::lex(text);
    const Lines lines(text);
    std::vector<Fold> folds;

    std::vector<Scope> stack;
    std::vector<std::size_t> conditionals, regions;
    for (const auto& token : lexed.tokens) {
        const Span token_span{token.offset, token.offset + token.text.size()};
        if (token.kind == lint::TokenKind::directive) {
            const auto name = directive_name(token.text);
            // A continued definition is one opaque lexer directive. Its full
            // physical span is directly foldable without interpreting macros.
            if (name == "define") append_fold(text, token_span, FoldKind::ordinary, folds);
            const auto region = name == "pragma" ? pragma_region_word(token.text) : std::string_view{};
            if (name == "if" || name == "ifdef" || name == "ifndef" || name == "endif" || !region.empty()) {
                const auto line = std::upper_bound(lines.spans.begin(), lines.spans.end(), token.offset,
                    [](std::size_t offset, Span span) { return offset < span.begin; });
                if (line != lines.spans.begin()) {
                    const auto span = *(line - 1);
                    if (!region.empty()) {
                        if (region == "region") regions.push_back(span.begin);
                        else if (!regions.empty()) {
                            append_fold(text, {regions.back(), span.end}, FoldKind::region, folds);
                            regions.pop_back();
                        }
                    } else if (name != "endif") {
                        conditionals.push_back(span.begin);
                    } else if (!conditionals.empty()) {
                        append_fold(text, {conditionals.back(), span.end}, FoldKind::ordinary, folds);
                        conditionals.pop_back();
                    }
                }
            }
            continue;
        }
        if (token.kind == lint::TokenKind::comment) {
            if (token.text.starts_with("/*")) append_fold(text, token_span, FoldKind::comment, folds);
            continue;
        }
        if (token.kind != lint::TokenKind::punctuation || token.text.size() != 1) continue;
        const char c = token.text.front();
        if (opening(c)) {
            stack.push_back({token_span, c});
        } else if (c == '}' || c == ']' || c == ')') {
            if (!stack.empty() && matching(stack.back().opener, c)) {
                const auto begin = stack.back().span.begin;
                stack.pop_back();
                const Span span{begin, token_span.end};
                // Matched multiline argument and bracket groups are useful
                // folds just like brace bodies. Single-line spans are ignored.
                append_fold(text, span, FoldKind::ordinary, folds);
            } else {
                // A mismatched closer invalidates pending enclosing scopes.
                stack.clear();
            }
        }
    }

    fold_line_comments(text, lines, lexed.tokens, folds);
    for (const auto span : import_blocks(text, lines, lexed.tokens)) append_fold(text, span, FoldKind::imports, folds);
    std::sort(folds.begin(), folds.end(), [](const Fold& a, const Fold& b) {
        if (a.span.begin != b.span.begin) return a.span.begin < b.span.begin;
        return a.span.end > b.span.end;
    });

    const bool line_only = line_folding_only(session);
    const auto limit = folding_limit(session);
    Json result = Json::array();
    std::set<std::tuple<std::size_t, std::size_t, FoldKind>> emitted_lines;
    for (const auto& fold : folds) {
        if (result.size() == limit) break;
        const auto start = offset_position(text, fold.span.begin);
        const auto end = offset_position(text, fold.span.end);
        // Distinct character ranges can collapse to the same line-only
        // folding item. Emit one selectable row before spending the limit.
        if (line_only && !emitted_lines.emplace(start.at("line").get<std::size_t>(),
                end.at("line").get<std::size_t>(), fold.kind).second) continue;
        Json item{{"startLine", start.at("line")}, {"endLine", end.at("line")}};
        if (!line_only) {
            item["startCharacter"] = start.at("character");
            item["endCharacter"] = end.at("character");
        }
        if (fold.kind == FoldKind::comment) item["kind"] = "comment";
        else if (fold.kind == FoldKind::imports) item["kind"] = "imports";
        else if (fold.kind == FoldKind::region) item["kind"] = "region";
        result.push_back(std::move(item));
    }
    return result;
}

} // namespace cx::editor
