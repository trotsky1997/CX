// SPDX-License-Identifier: Apache-2.0
#include "editor_protocol.hpp"
#include <algorithm>
#include <cctype>
#include <limits>
#include <map>
#include <set>
#include <string_view>
#include <vector>

namespace cx::editor {
namespace {
constexpr std::size_t missing = std::numeric_limits<std::size_t>::max();
constexpr std::size_t max_tokens = 32768, max_declarations = 4096;
enum class Lexeme { identifier, keyword, number, literal, comment, punctuation };
struct Token {
    string text;
    std::size_t begin, end, scope = 0, match = missing, opened_scope = missing;
    Lexeme kind;
};
struct Scope { std::size_t begin, end, parent; };
const std::set<string>& keywords() {
    static const std::set<string> words{
        "alignas", "alignof", "and", "asm", "auto", "bool", "break", "case", "catch", "char",
        "char8_t", "char16_t", "char32_t", "class", "concept", "const", "consteval", "constexpr",
        "constinit", "const_cast", "continue", "co_await", "co_return", "co_yield", "decltype",
        "default", "delete", "do", "double", "dynamic_cast", "else", "enum", "explicit", "export",
        "extern", "false", "float", "for", "friend", "goto", "if", "import", "inline", "int",
        "long", "module", "mutable", "namespace", "new", "noexcept", "not", "nullptr", "operator",
        "or", "private", "protected", "public", "register", "reinterpret_cast", "requires", "return",
        "short", "signed", "sizeof", "static", "static_assert", "static_cast", "struct", "switch",
        "template", "this", "thread_local", "throw", "true", "try", "type", "typedef", "typeid",
        "typename", "union", "unsigned", "using", "virtual", "void", "volatile", "wchar_t", "while", "xor"
    };
    return words;
}
bool identifier_start(unsigned char c) { return std::isalpha(c) || c == '_' || c >= 0x80; }
bool identifier_part(unsigned char c) { return identifier_start(c) || std::isdigit(c); }
string trimmed(std::string_view text) {
    while (!text.empty() && std::isspace(static_cast<unsigned char>(text.front()))) text.remove_prefix(1);
    while (!text.empty() && std::isspace(static_cast<unsigned char>(text.back()))) text.remove_suffix(1);
    return string(text);
}
struct Positions {
    const string& text;
    std::vector<std::size_t> lines{0};
    explicit Positions(const string& input) : text(input) {
        for (std::size_t i = 0; i < text.size(); ++i) {
            if (text[i] == '\r' && i + 1 < text.size() && text[i + 1] == '\n') ++i;
            if (text[i] == '\r' || text[i] == '\n') lines.push_back(i + 1);
        }
    }
    Json at(std::size_t offset) const {
        offset = std::min(offset, text.size());
        const auto line = static_cast<std::size_t>(std::upper_bound(lines.begin(), lines.end(), offset) - lines.begin() - 1);
        const auto start = lines[line];
        const auto end = line + 1 < lines.size() ? lines[line + 1] : text.size();
        auto position = offset_position(text.substr(start, end - start), offset - start);
        position["line"] = line;
        return position;
    }
    Json range(std::size_t begin, std::size_t end) const { return {{"start", at(begin)}, {"end", at(end)}}; }
};

struct SourceModel {
    const string& text;
    const string& uri;
    Positions positions;
    std::vector<Token> tokens;
    std::vector<Scope> scopes;
    Json diagnostics = Json::array(), declarations = Json::array(), imports = Json::array();
    bool truncated = false;
    SourceModel(const string& source, const string& name) : text(source), uri(name), positions(source) {}
    void diagnostic(const char* code, const string& message, std::size_t begin, std::size_t end, int severity = 1) {
        if (diagnostics.size() < 128)
            diagnostics.push_back({{"range", positions.range(begin, end)}, {"severity", severity},
                                   {"code", code}, {"source", "cxlsp"}, {"message", message}});
    }
    void emit(std::size_t begin, std::size_t end, Lexeme kind) {
        tokens.push_back({text.substr(begin, end - begin), begin, end, 0, missing, missing, kind});
    }
    void lex() {
        for (std::size_t i = 0; i < text.size();) {
            if (tokens.size() >= max_tokens) { truncated = true; break; }
            const auto begin = i;
            const unsigned char c = static_cast<unsigned char>(text[i]);
            if (std::isspace(c)) { ++i; continue; }
            if (text.compare(i, 2, "//") == 0) {
                const auto end = text.find_first_of("\r\n", i + 2);
                i = end == string::npos ? text.size() : end;
                emit(begin, i, Lexeme::comment); continue;
            }
            if (text.compare(i, 2, "/*") == 0) {
                const auto end = text.find("*/", i + 2);
                i = end == string::npos ? text.size() : end + 2;
                if (end == string::npos) diagnostic("CXLSP0001", "Unterminated block comment", begin, std::min(begin + 2, text.size()));
                emit(begin, i, Lexeme::comment); continue;
            }
            if (c == '#') {
                const auto line = text.rfind('\n', i);
                const auto start = line == string::npos ? 0 : line + 1;
                if (trimmed(std::string_view(text).substr(start, i - start)).empty()) {
                    do {
                        auto end = text.find('\n', i);
                        if (end == string::npos) { i = text.size(); break; }
                        auto tail = end;
                        if (tail && text[tail - 1] == '\r') --tail;
                        const bool continued = tail && text[tail - 1] == '\\';
                        i = end + 1;
                        if (!continued) break;
                    } while (i < text.size());
                    continue;
                }
            }
            std::size_t quote = i;
            bool raw = false;
            for (const char* prefix : {"u8R\"", "uR\"", "UR\"", "LR\"", "R\""}) {
                const std::string_view spelling(prefix);
                if (text.compare(i, spelling.size(), spelling) == 0) {
                    quote = i + spelling.size() - 1; raw = true; break;
                }
            }
            if (raw) {
                const auto open = text.find('(', quote + 1);
                if (open != string::npos && open - quote - 1 <= 16) {
                    const auto delimiter = text.substr(quote + 1, open - quote - 1);
                    const auto close_text = ")" + delimiter + "\"";
                    const auto end = text.find(close_text, open + 1);
                    i = end == string::npos ? text.size() : end + close_text.size();
                    if (end == string::npos) diagnostic("CXLSP0003", "Unterminated raw string literal", begin, open + 1);
                    emit(begin, i, Lexeme::literal); continue;
                }
            }
            if (!raw) {
                for (const char* prefix : {"u8", "u", "U", "L"}) {
                    const std::string_view spelling(prefix);
                    if (text.compare(i, spelling.size(), spelling) == 0 && i + spelling.size() < text.size() &&
                        (text[i + spelling.size()] == '\"' || text[i + spelling.size()] == '\'')) {
                        quote = i + spelling.size(); break;
                    }
                }
            }
            if (text[quote] == '\"' || text[quote] == '\'') {
                const auto delimiter = text[quote];
                i = quote + 1;
                bool closed = false;
                while (i < text.size()) {
                    if (text[i] == delimiter) { ++i; closed = true; break; }
                    if (text[i] == '\n' || text[i] == '\r') break;
                    if (text[i] == '\\' && i + 1 < text.size()) {
                        i += 2;
                        if (text[i - 1] == '\r' && i < text.size() && text[i] == '\n') ++i;
                    } else ++i;
                }
                if (!closed) diagnostic("CXLSP0002", "Unterminated string or character literal", begin, quote + 1);
                emit(begin, i, Lexeme::literal); continue;
            }
            if (identifier_start(c)) {
                ++i;
                while (i < text.size() && identifier_part(static_cast<unsigned char>(text[i]))) ++i;
                emit(begin, i, keywords().contains(text.substr(begin, i - begin)) ? Lexeme::keyword : Lexeme::identifier);
                continue;
            }
            if (std::isdigit(c)) {
                ++i;
                while (i < text.size() && (identifier_part(static_cast<unsigned char>(text[i])) || text[i] == '.' || text[i] == '\'')) ++i;
                emit(begin, i, Lexeme::number); continue;
            }
            const auto pair = std::string_view(text).substr(i, 2);
            if (pair == "::" || pair == "->" || pair == "&&" || pair == "||" || pair == "==" ||
                pair == "!=" || pair == "<=" || pair == ">=" || pair == "++" || pair == "--") i += 2;
            else ++i;
            emit(begin, i, Lexeme::punctuation);
        }
        if (truncated) {
            const auto at = tokens.empty() ? 0 : tokens.back().end;
            diagnostic("CXLSP-LIMIT", "Local source model reached its token limit; later source has not been indexed", at, at, 3);
        }
    }
    bool ancestor(std::size_t outer, std::size_t inner) const {
        for (;;) {
            if (outer == inner) return true;
            if (inner == 0) return false;
            inner = scopes[inner].parent;
        }
    }
    Json build(bool cpp2) {
        lex();
        std::vector<Token> comments;
        std::vector<Token> code;
        for (auto& token : tokens) {
            if (token.kind == Lexeme::comment) comments.push_back(std::move(token));
            else code.push_back(std::move(token));
        }
        tokens = std::move(code);
        scopes.push_back({0, text.size(), 0});
        std::vector<std::size_t> delimiters;
        std::size_t scope = 0;
        for (std::size_t i = 0; i < tokens.size(); ++i) {
            auto& token = tokens[i];
            token.scope = scope;
            if (token.text == "(" || token.text == "[" || token.text == "{") {
                delimiters.push_back(i);
                if (token.text == "{") {
                    token.opened_scope = scopes.size();
                    scopes.push_back({token.begin, text.size(), scope});
                    scope = token.opened_scope;
                }
            } else if (token.text == ")" || token.text == "]" || token.text == "}") {
                const string expected = token.text == ")" ? "(" : token.text == "]" ? "[" : "{";
                if (!delimiters.empty() && tokens[delimiters.back()].text == expected) {
                    const auto opening = delimiters.back(); delimiters.pop_back();
                    token.match = opening; tokens[opening].match = i;
                }
                if (token.text == "}" && scope) {
                    scopes[scope].end = token.end;
                    scope = scopes[scope].parent;
                }
            }
        }
        std::vector<std::size_t> declared(tokens.size(), missing), parameter_owner(tokens.size(), missing);
        auto statement_start = [&](std::size_t index) {
            auto start = index;
            while (start && index - start < 32) {
                const auto& prior = tokens[start - 1].text;
                if (prior == ";" || prior == "{" || prior == "}" || prior == "=" || prior == "," || prior == "(" || prior == ")") break;
                --start;
            }
            return start;
        };
        auto statement_end = [&](std::size_t index) {
            for (auto end = index; end < tokens.size() && end - index < 512; ++end) {
                if (tokens[end].text == ";") return end;
                if (tokens[end].text == "{" && tokens[end].match != missing) return tokens[end].match;
                if (tokens[end].text == "}") return end;
            }
            return index;
        };
        auto add = [&](std::size_t index, int kind, std::size_t start, std::size_t end,
                       string type, std::size_t own_scope, bool parameter = false) {
            if (declared[index] != missing || declarations.size() >= max_declarations) return missing;
            const auto selected = positions.range(tokens[index].begin, tokens[index].end);
            const auto header_end = std::min(tokens[end].end, tokens[index].end + std::size_t(320));
            string detail = trimmed(std::string_view(text).substr(tokens[start].begin, header_end - tokens[start].begin));
            const auto body = detail.find('{');
            if (body != string::npos) detail.resize(body);
            const auto number = declarations.size();
            declarations.push_back({{"name", tokens[index].text}, {"kind", kind}, {"range", positions.range(tokens[start].begin, tokens[end].end)},
                {"selectionRange", selected}, {"detail", trimmed(detail)}, {"provider", "cxlsp-source"},
                {"scope", own_scope}, {"offset", tokens[index].begin}, {"token", index}, {"typeSpelling", std::move(type)},
                {"parameter", parameter}, {"definition", {{"uri", uri}, {"range", selected}}},
                {"declaration", {{"uri", uri}, {"range", selected}}}});
            declared[index] = number;
            return number;
        };
        const std::set<string> not_type{"return", "co_return", "co_await", "co_yield", "throw", "delete", "new", "case", "goto", "using", "namespace", "import", "module", "else", "break", "continue"};
        for (std::size_t i = 0; i < tokens.size(); ++i) {
            const auto& token = tokens[i];
            if ((token.text == "module" || token.text == "import") && i + 1 < tokens.size()) {
                auto end = i + 1;
                while (end < tokens.size() && end - i < 32 && tokens[end].text != ";") ++end;
                if (end < tokens.size() && tokens[end].text == ";") {
                    auto name = trimmed(std::string_view(text).substr(tokens[i + 1].begin, tokens[end].begin - tokens[i + 1].begin));
                    imports.push_back({{"kind", token.text}, {"name", name}, {"range", positions.range(token.begin, tokens[end].end)},
                                       {"resolved", false}, {"provider", "cxlsp-source"}});
                    if (token.text == "module" && tokens[i + 1].kind == Lexeme::identifier)
                        add(i + 1, 2, i, end, {}, token.scope);
                }
            }
            if (token.kind != Lexeme::identifier || declared[i] != missing) continue;
            if (i && (tokens[i - 1].text == "namespace" || tokens[i - 1].text == "class" ||
                      tokens[i - 1].text == "struct" || tokens[i - 1].text == "enum")) {
                const auto& preceding = tokens[i - 1].text;
                auto next = i + 1;
                if (next < tokens.size() && (tokens[next].text == "{" || tokens[next].text == ";" || tokens[next].text == ":" || tokens[next].text == "final")) {
                    const auto end = statement_end(i);
                    add(i, preceding == "namespace" ? 3 : preceding == "enum" ? 10 : preceding == "struct" ? 23 : 5,
                        i - 1, end, {}, token.scope);
                    continue;
                }
            }
            if (i && tokens[i - 1].text == "using" && i + 1 < tokens.size() && tokens[i + 1].text == "=") {
                const auto end = statement_end(i);
                add(i, 26, i - 1, end, trimmed(std::string_view(text).substr(tokens[i + 1].end, tokens[end].begin - tokens[i + 1].end)), token.scope);
                continue;
            }
            std::size_t opening = i + 1;
            bool cpp2_declaration = cpp2 && opening < tokens.size() && tokens[opening].text == ":";
            if (cpp2_declaration) ++opening;
            if (opening >= tokens.size()) continue;
            const bool function = tokens[opening].text == "(" && tokens[opening].match != missing;
            const bool typed_before = i && !not_type.contains(tokens[i - 1].text) &&
                (tokens[i - 1].kind == Lexeme::identifier || tokens[i - 1].kind == Lexeme::keyword ||
                 tokens[i - 1].text == "*" || tokens[i - 1].text == "&" || tokens[i - 1].text == "&&" || tokens[i - 1].text == ">");
            if (!cpp2_declaration && !typed_before) continue;
            const auto start = cpp2_declaration ? i : statement_start(i);
            string type = cpp2_declaration ? string{} : trimmed(std::string_view(text).substr(tokens[start].begin, token.begin - tokens[start].begin));
            if (function) {
                const auto close = tokens[opening].match;
                auto after = close + 1;
                while (after < tokens.size() && after - close < 64 && tokens[after].text != "{" && tokens[after].text != ";" && tokens[after].text != "=" && tokens[after].text != "}") ++after;
                if (after >= tokens.size() || tokens[after].text == "}") continue;
                const auto end = tokens[after].text == "{" && tokens[after].match != missing ? tokens[after].match : statement_end(after);
                const auto number = add(i, 12, start, end, type, token.scope);
                if (number == missing) continue;
                auto& declaration = declarations[number];
                declaration["detail"] = trimmed(std::string_view(text).substr(tokens[start].begin, tokens[after].begin - tokens[start].begin));
                Json parameters = Json::array();
                std::size_t parameter_start = opening + 1;
                for (auto j = opening + 1; j <= close; ++j) {
                    if (j != close && (tokens[j].text == "(" || tokens[j].text == "[" || tokens[j].text == "{" ) && tokens[j].match != missing) {
                        j = tokens[j].match; continue;
                    }
                    if (j == close || tokens[j].text == ",") {
                        if (parameter_start < j)
                            parameters.push_back({{"label", trimmed(std::string_view(text).substr(tokens[parameter_start].begin, tokens[j].begin - tokens[parameter_start].begin))}});
                        parameter_start = j + 1;
                    }
                }
                declaration["signature"] = {{"signatures", Json::array({{{"label", declaration["detail"]}, {"parameters", parameters}}})}, {"activeSignature", 0}};
                if (tokens[after].opened_scope == missing) {
                    declaration["parameterScope"] = scopes.size();
                    scopes.push_back({tokens[opening].begin, tokens[close].end, token.scope});
                } else declaration["parameterScope"] = tokens[after].opened_scope;
                for (auto j = opening + 1; j < close; ++j) parameter_owner[j] = number;
                continue;
            }
            const auto& following = tokens[opening].text;
            const bool parameter = parameter_owner[i] != missing;
            if (!cpp2_declaration && following != "=" && following != ";" && following != "," && following != "[" && following != "{" && !(parameter && following == ")")) continue;
            if (cpp2_declaration) {
                auto type_end = opening;
                while (type_end < tokens.size() && tokens[type_end].text != "=" && tokens[type_end].text != ";" && tokens[type_end].text != "{") ++type_end;
                const auto end = type_end < tokens.size() ? tokens[type_end].begin : text.size();
                type = trimmed(std::string_view(text).substr(tokens[opening].begin, end - tokens[opening].begin));
            }
            auto own_scope = token.scope;
            if (parameter) own_scope = declarations[parameter_owner[i]]["parameterScope"].get<std::size_t>();
            const auto end = parameter ? i : statement_end(i);
            add(i, type.find("const") != string::npos ? 14 : 13, start, end, type, own_scope, parameter);
        }
        std::map<string, std::vector<std::size_t>> names;
        for (std::size_t i = 0; i < declarations.size(); ++i) names[declarations[i]["name"].get<string>()].push_back(i);
        Json occurrences = Json::array(), semantic = Json::array(), types = Json::array(), calls = Json::array();
        for (std::size_t i = 0; i < tokens.size(); ++i) {
            const auto& token = tokens[i];
            std::size_t binding = declared[i];
            if (binding == missing && token.kind == Lexeme::identifier && names.contains(token.text) &&
                !(i && (tokens[i - 1].text == "." || tokens[i - 1].text == "->" || tokens[i - 1].text == "::")) &&
                !(i + 1 < tokens.size() && tokens[i + 1].text == "::")) {
                std::size_t best_scope = missing;
                bool ambiguous = false;
                for (const auto index : names[token.text]) {
                    const auto& declaration = declarations[index];
                    const auto declared_scope = declaration["scope"].get<std::size_t>();
                    if (declaration["offset"].get<std::size_t>() > token.begin || !ancestor(declared_scope, token.scope)) continue;
                    if (best_scope == missing || (declared_scope != best_scope && ancestor(best_scope, declared_scope))) {
                        binding = index; best_scope = declared_scope; ambiguous = false;
                    } else if (declared_scope == best_scope) ambiguous = true;
                }
                if (ambiguous) binding = missing;
            }
            int token_type = -1, modifiers = 0;
            if (token.kind == Lexeme::keyword) token_type = 7;
            else if (token.kind == Lexeme::literal) token_type = 8;
            else if (token.kind == Lexeme::number) token_type = 9;
            else if (token.kind == Lexeme::punctuation) token_type = 11;
            if (binding != missing) {
                const auto& declaration = declarations[binding];
                const int kind = declaration["kind"].get<int>();
                token_type = declaration.value("parameter", false) ? 6 : kind == 3 ? 0 : kind == 5 || kind == 23 ? 2 : kind == 10 ? 3 : kind == 12 ? 4 : kind == 26 ? 1 : 5;
                modifiers = declared[i] != missing ? 1 : 0;
                if (kind == 14) modifiers |= 4;
                const auto range = positions.range(token.begin, token.end);
                occurrences.push_back({{"range", range}, {"symbol", binding}, {"offset", token.begin}, {"end", token.end}});
                if (kind == 12 && declared[i] == missing && i + 1 < tokens.size() && tokens[i + 1].text == "(") {
                    const auto closing = tokens[i + 1].match;
                    const auto limit = closing == missing ? tokens.size() : closing;
                    Json commas = Json::array();
                    for (auto j = i + 2; j < limit; ++j) {
                        if ((tokens[j].text == "(" || tokens[j].text == "[" || tokens[j].text == "{") && tokens[j].match != missing) {
                            j = tokens[j].match; continue;
                        }
                        if (tokens[j].text == ",") commas.push_back(tokens[j].begin);
                    }
                    calls.push_back({{"begin", tokens[i + 1].end}, {"end", closing == missing ? text.size() : tokens[closing].begin},
                        {"symbol", binding}, {"callee", token.begin}, {"commas", commas}});
                }
                if (!declaration["typeSpelling"].get_ref<const string&>().empty())
                    types.push_back({{"range", range}, {"cx", {{"provider", "cxlsp-source"}, {"kind", "written-declaration"},
                        {"spelling", declaration["typeSpelling"]}, {"computed", false}}}});
            }
            if (token_type >= 0) semantic.push_back({{"range", positions.range(token.begin, token.end)}, {"type", token_type}, {"modifiers", modifiers}});
        }
        for (const auto& comment : comments)
            semantic.push_back({{"range", positions.range(comment.begin, comment.end)}, {"type", 10}, {"modifiers", 0}});
        Json symbols = Json::array(), completions = Json::array();
        for (const auto& declaration : declarations) {
            Json symbol = declaration;
            symbol["hover"] = declaration["detail"].get<string>() + "\n\nCXLSP local source declaration; compiler type inference has not been performed.";
            symbols.push_back(std::move(symbol));
            completions.push_back({{"label", declaration["name"]}, {"kind", declaration["kind"] == 12 ? 3 : 6},
                {"detail", declaration["detail"]}, {"data", {{"provider", "cxlsp-source"}}}});
        }
        Json scope_records = Json::array();
        for (const auto& current : scopes) scope_records.push_back({{"begin", current.begin}, {"end", current.end}, {"parent", current.parent}});
        return {{"uri", uri}, {"provider", "cxlsp-source"}, {"language", cpp2 ? "cpp2" : "cpp"},
            {"symbols", symbols}, {"declarations", declarations}, {"diagnostics", diagnostics}, {"types", types},
            {"completions", completions}, {"imports", imports}, {"occurrences", occurrences}, {"calls", calls}, {"semantic", semantic},
            {"scopes", scope_records}, {"truncated", truncated}, {"compilerSemantics", false}};
    }
};
}

Json local_document_facts(const string& uri, const Json& document) {
    if (!document.is_object() || !document.contains("text") || !document["text"].is_string())
        throw RpcFault(-32602, "CXLSP requires the current document text");
    const auto& text = document["text"].get_ref<const string&>();
    const auto language = document.value("languageId", string("cpp"));
    if (language != "c" && language != "cpp" && language != "c++" && language != "cpp2") {
        return {{"uri", uri}, {"version", document.value("version", Json(nullptr))}, {"text", text}, {"provider", "cxlsp-source"},
            {"language", language}, {"symbols", Json::array()}, {"declarations", Json::array()}, {"diagnostics", Json::array()},
            {"types", Json::array()}, {"completions", Json::array()}, {"imports", Json::array()}, {"occurrences", Json::array()},
            {"semantic", Json::array()}, {"calls", Json::array()}, {"scopes", Json::array({{{"begin", 0}, {"end", text.size()}, {"parent", 0}}})},
            {"truncated", false}, {"compilerSemantics", false}, {"sourceModelSupported", false}};
    }
    SourceModel model(text, uri);
    auto result = model.build(language == "cpp2" || uri.ends_with(".h2"));
    result["language"] = language == "c++" ? "cpp" : language;
    result["sourceModelSupported"] = true;
    if (document.contains("version")) result["version"] = document["version"];
    result["text"] = text;
    return result;
}
} // namespace cx::editor
