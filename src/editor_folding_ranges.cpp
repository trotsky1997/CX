// SPDX-License-Identifier: Apache-2.0
#include "editor_folding_ranges.hpp"
#include "editor_current.hpp"
#include "cxlint.hpp"

#include <algorithm>
#include <cctype>
#include <cstddef>
#include <string_view>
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

struct Fold {
    Span span;
    bool comment = false;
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

void append_fold(const string& text, Span span, bool comment, std::vector<Fold>& folds) {
    if (span.begin <= span.end && span.end <= text.size() && has_line_break(text, span))
        folds.push_back({span, comment});
}

std::string_view trim_left(std::string_view value) {
    while (!value.empty() && std::isspace(static_cast<unsigned char>(value.front())))
        value.remove_prefix(1);
    return value;
}

bool import_or_include_line(std::string_view line) {
    line = trim_left(line);
    // Keep the test anchored at the start of a source line so ordinary mentions
    // in comments and strings do not create import folds.
    return line.starts_with("#include") || line.starts_with("#import") ||
           line.starts_with("import ") || line.starts_with("import\t") ||
           line.starts_with("export import ") || line.starts_with("export import\t");
}

bool blank_line(std::string_view line) {
    line = trim_left(line);
    return line.empty();
}

std::vector<Span> import_blocks(const string& text, const Lines& lines) {
    std::vector<Span> result;
    std::size_t i = 0;
    while (i < lines.spans.size()) {
        if (!import_or_include_line(std::string_view(text).substr(
                lines.spans[i].begin, lines.spans[i].end - lines.spans[i].begin))) {
            ++i;
            continue;
        }
        const auto first = i;
        std::size_t last_import = i;
        ++i;
        while (i < lines.spans.size()) {
            const auto line = std::string_view(text).substr(
                lines.spans[i].begin, lines.spans[i].end - lines.spans[i].begin);
            if (import_or_include_line(line)) {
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
                if (next < lines.spans.size() && import_or_include_line(std::string_view(text).substr(
                        lines.spans[next].begin,
                        lines.spans[next].end - lines.spans[next].begin))) {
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

bool line_folding_only(const Session& session) {
    const auto& caps = session.client_capabilities;
    if (!caps.is_object() || !caps.contains("textDocument")) return false;
    const auto& text_document = caps.at("textDocument");
    if (!text_document.is_object() || !text_document.contains("foldingRange")) return false;
    const auto& folding = text_document.at("foldingRange");
    return folding.is_object() && folding.value("lineFoldingOnly", false);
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
    std::vector<std::size_t> conditionals;
    for (const auto& token : lexed.tokens) {
        const Span token_span{token.offset, token.offset + token.text.size()};
        if (token.kind == lint::TokenKind::directive) {
            const auto name = directive_name(token.text);
            if (name == "if" || name == "ifdef" || name == "ifndef" || name == "endif") {
                const auto line = std::upper_bound(lines.spans.begin(), lines.spans.end(), token.offset,
                    [](std::size_t offset, Span span) { return offset < span.begin; });
                if (line != lines.spans.begin()) {
                    const auto span = *(line - 1);
                    if (name != "endif") {
                        conditionals.push_back(span.begin);
                    } else if (!conditionals.empty()) {
                        append_fold(text, {conditionals.back(), span.end}, false, folds);
                        conditionals.pop_back();
                    }
                }
            }
            continue;
        }
        if (token.kind == lint::TokenKind::comment) {
            if (token.text.starts_with("/*")) append_fold(text, token_span, true, folds);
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
                if (c == '}') append_fold(text, span, false, folds);
            } else {
                // A mismatched closer invalidates pending enclosing scopes.
                stack.clear();
            }
        }
    }

    for (const auto span : import_blocks(text, lines)) append_fold(text, span, false, folds);
    std::sort(folds.begin(), folds.end(), [](const Fold& a, const Fold& b) {
        if (a.span.begin != b.span.begin) return a.span.begin < b.span.begin;
        return a.span.end > b.span.end;
    });

    const bool line_only = line_folding_only(session);
    Json result = Json::array();
    for (const auto& fold : folds) {
        if (result.size() == max_folding_ranges) break;
        const auto start = offset_position(text, fold.span.begin);
        const auto end = offset_position(text, fold.span.end);
        Json item{{"startLine", start.at("line")}, {"endLine", end.at("line")}};
        if (!line_only) {
            item["startCharacter"] = start.at("character");
            item["endCharacter"] = end.at("character");
        }
        if (fold.comment) item["kind"] = "comment";
        result.push_back(std::move(item));
    }
    return result;
}

} // namespace cx::editor
