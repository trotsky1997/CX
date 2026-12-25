// SPDX-License-Identifier: Apache-2.0
#include "cxfmt_internal.hpp"
#include <algorithm>
#include <string_view>

namespace cx::fmt::detail {
namespace {
bool digit(char c) { return c >= '0' && c <= '9'; }
bool alpha(char c) { return (c >= 'a' && c <= 'z') || (c >= 'A' && c <= 'Z'); }
bool hex(char c) { return digit(c) || (c >= 'a' && c <= 'f') || (c >= 'A' && c <= 'F'); }
bool horizontal(char c) { return c == ' ' || c == '\t' || c == '\v' || c == '\f'; }
bool space(char c) { return horizontal(c) || c == '\r' || c == '\n'; }
bool ident_start(char c) { return alpha(c) || c == '_' || static_cast<unsigned char>(c) >= 128; }
bool ident_part(char c) { return ident_start(c) || digit(c); }

// Return the length of a universal character name at this byte, if present.
std::size_t ucn(std::string_view s, std::size_t p) {
    if (p >= s.size() || s[p] != '\\' || s.size()-p < 2) return 0;
    const auto n = s[p+1] == 'u' ? 4u : s[p+1] == 'U' ? 8u : 0u;
    if (!n || s.size()-p < n+2) return 0;
    for (unsigned i = 0; i < n; ++i) if (!hex(s[p+2+i])) return 0;
    return n+2;
}
std::size_t identifier(std::string_view s, std::size_t p) {
    while (p < s.size()) {
        if (ident_part(s[p])) ++p;
        else if (const auto n = ucn(s, p)) p += n;
        else break;
    }
    return p;
}
std::size_t newline_length(std::string_view s, std::size_t p) {
    if (p >= s.size()) return 0;
    if (s[p] == '\n') return 1;
    if (s[p] == '\r') return p+1 < s.size() && s[p+1] == '\n' ? 2 : 1;
    return 0;
}
bool line_start(std::string_view s, std::size_t p) {
    while (p && horizontal(s[p-1])) --p;
    return !p || s[p-1] == '\n' || s[p-1] == '\r' ||
        (p == 3 && s.substr(0, 3) == "\xef\xbb\xbf");
}
std::size_t logical_line_end(std::string_view s, std::size_t p) {
    while (p < s.size()) {
        const auto n = newline_length(s, p);
        if (!n) { ++p; continue; }
        if (p && s[p-1] == '\\') { p += n; continue; }
        break;
    }
    return p;
}
std::string_view trim(std::string_view s) {
    while (!s.empty() && space(s.front())) s.remove_prefix(1);
    while (!s.empty() && space(s.back())) s.remove_suffix(1);
    return s;
}
int format_marker(std::string_view comment, bool block) {
    if (comment.size() < 2) return 0;
    comment.remove_prefix(2);
    if (block && comment.ends_with("*/")) comment.remove_suffix(2);
    comment = trim(comment);
    if (comment == "cxfmt: off" || comment == "fmt: off") return -1;
    if (comment == "cxfmt: on" || comment == "fmt: on") return 1;
    return 0;
}
std::size_t number_end(std::string_view s, std::size_t p) {
    ++p;
    while (p < s.size()) {
        const char c = s[p];
        if (ident_part(c) || c == '.') { ++p; continue; }
        if (const auto n = ucn(s, p)) { p += n; continue; }
        if (c == '\'' && p+1 < s.size() && (ident_part(s[p+1]) || ucn(s, p+1))) {
            ++p;
            continue;
        }
        if ((c == '+' || c == '-') && p &&
            (s[p-1] == 'e' || s[p-1] == 'E' || s[p-1] == 'p' || s[p-1] == 'P')) {
            ++p;
            continue;
        }
        break;
    }
    return p;
}
constexpr std::string_view punctuators[] = {
    "%:%:", "<<=", ">>=", "<=>", "->*", "...", "::", ".*", "->", "++", "--",
    "<<", ">>", "<=", ">=", "==", "!=", "&&", "||", "*=", "/=", "%=", "+=", "-=",
    "&=", "^=", "|=", "##", "<:", ":>", "<%", "%>", "%:", "=>"
};
std::size_t punctuation_end(std::string_view s, std::size_t p) {
    // C++'s <:: exception keeps a following scope qualifier intact.
    if (s.substr(p).starts_with("<::") &&
        (s.size()-p == 3 || (s[p+3] != ':' && s[p+3] != '>'))) return p+1;
    for (auto op : punctuators) if (s.substr(p).starts_with(op)) return p+op.size();
    return p+1;
}
bool macro_name(const Token& token, const Style& style) {
    if(token.kind != Kind::word) return false;
    if(std::find(style.macros.begin(),style.macros.end(),token.text)!=style.macros.end())
        return true;
    if(!style.preserve_uppercase_macros) return false;
    bool uppercase=false;
    for(char c:token.text) {
        if(c>='A' && c<='Z') uppercase=true;
        else if(!digit(c) && c!='_') return false;
    }
    return uppercase;
}

void protect_macro_calls(Document& doc, std::string_view source, const Style& style) {
    std::vector<Token> tokens;
    tokens.reserve(doc.tokens.size());
    for(std::size_t i=0;i<doc.tokens.size();++i) {
        const auto& name=doc.tokens[i];
        bool protected_call=false;
        if(!name.disabled && macro_name(name,style) && i+1<doc.tokens.size() &&
           doc.tokens[i+1].kind==Kind::punctuation && doc.tokens[i+1].text=="(") {
            unsigned depth=0;
            for(std::size_t j=i+1;j<doc.tokens.size();++j) {
                const auto& token=doc.tokens[j];
                if(token.disabled || token.kind==Kind::directive) break;
                if(token.kind!=Kind::punctuation) continue;
                if(token.text=="(") ++depth;
                else if(token.text==")" && --depth==0) {
                    tokens.push_back({Kind::opaque,name.begin,token.end,
                        source.substr(name.begin,token.end-name.begin),false});
                    i=j;
                    protected_call=true;
                    break;
                }
            }
        }
        if(!protected_call) tokens.push_back(name);
    }
    doc.tokens=std::move(tokens);
}

bool conditional_directive(const Token& token) {
    if(token.kind!=Kind::directive) return false;
    const auto name=directive_name(token.text);
    return name=="if" || name=="ifdef" || name=="ifndef" ||
           name=="elif" || name=="elifdef" || name=="elifndef" || name=="else" || name=="endif";
}

void report_delimiters(Document& doc, std::string_view source) {
    if(!doc.diagnostics.empty() ||
       std::any_of(doc.tokens.begin(),doc.tokens.end(),[](const auto& token){
           return token.disabled || conditional_directive(token);
       })) return;
    std::vector<Token> stack;
    for(const auto& token:doc.tokens) {
        if(token.disabled || token.kind!=Kind::punctuation) continue;
        const auto p=token.text;
        if(p=="(" || p=="[" || p=="{" || p=="<:" || p=="<%") stack.push_back(token);
        else if(p==")" || p=="]" || p=="}" || p==":>" || p=="%>") {
            const auto opening=stack.empty()?std::string_view{}:stack.back().text;
            if((opening=="(" && p==")") ||
               ((opening=="[" || opening=="<:") && (p=="]" || p==":>")) ||
               ((opening=="{" || opening=="<%") && (p=="}" || p=="%>"))) stack.pop_back();
            else {
                doc.diagnostics.push_back(diagnostic(source,"CXFMT104","Mismatched delimiter",token.begin,token.end));
                return;
            }
        }
    }
    if(!stack.empty()) {
        const auto& token=stack.back();
        doc.diagnostics.push_back(diagnostic(source,"CXFMT104","Unclosed delimiter",token.begin,token.end));
    }
}
} // namespace

std::string_view directive_name(std::string_view line) {
    const auto eol = line.find_first_of("\r\n");
    line = line.substr(0, eol);
    std::size_t pos = line.starts_with("%:") ? 2 : line.starts_with("#") ? 1 : 0;
    if (!pos) return {};
    while (pos < line.size()) {
        if (horizontal(line[pos])) { ++pos; continue; }
        if (!line.substr(pos).starts_with("/*")) break;
        const auto end = line.find("*/", pos + 2);
        if (end == std::string_view::npos) return {};
        pos = end + 2;
    }
    return line.substr(pos, identifier(line, pos) - pos);
}

Document lex_cpp(std::string_view source, const Style& style) {
    Document doc;
    std::size_t p = source.starts_with("\xef\xbb\xbf") ? 3 : 0;
    bool disabled = false;
    const auto size = source.size();
    auto emit = [&](Kind kind, std::size_t begin, std::size_t end) {
        doc.tokens.push_back({kind, begin, end, source.substr(begin, end-begin), disabled});
    };
    auto error = [&](const char* code, const char* message, std::size_t begin, std::size_t end) {
        doc.diagnostics.push_back(diagnostic(source, code, message, begin, end));
    };
    while (p < size) {
        if (space(source[p])) { ++p; continue; }
        const auto begin = p;
        const auto rest = source.substr(p);
        if ((source[p] == '#' || rest.starts_with("%:")) && line_start(source, p)) {
            p = logical_line_end(source, p);
            emit(Kind::directive, begin, p);
            continue;
        }
        if (rest.starts_with("//") || rest.starts_with("/*")) {
            const bool block = rest[1] == '*';
            if (block) {
                const auto end = source.find("*/", p+2);
                if (end == std::string_view::npos) {
                    p = size;
                    error("CXFMT101", "Unterminated block comment", begin, p);
                } else p = end+2;
            } else p = logical_line_end(source, p+2);
            const int marker = format_marker(source.substr(begin, p-begin), block);
            if (marker < 0) disabled = true;
            emit(block ? Kind::block_comment : Kind::line_comment, begin, p);
            if (marker > 0) disabled = false;
            continue;
        }
        // Check literal prefixes before identifiers. A prefix is recognized only
        // when it is immediately followed by its opening quote.
        std::size_t quote = p;
        if (rest.starts_with("u8")) quote += 2;
        else if (source[p] == 'u' || source[p] == 'U' || source[p] == 'L') ++quote;
        bool raw = false;
        if (quote < size && source[quote] == 'R' && quote+1 < size && source[quote+1] == '"') {
            raw = true;
            ++quote;
        }
        if (quote < size && (source[quote] == '"' || (!raw && source[quote] == '\''))) {
            if (raw) {
                const auto delim_begin = quote+1;
                auto q = delim_begin;
                while (q < size && q-delim_begin <= 16 && source[q] != '(' &&
                       !space(source[q]) && source[q] != ')' && source[q] != '\\' &&
                       static_cast<unsigned char>(source[q]) >= 32 && source[q] != 127) ++q;
                if (q >= size || source[q] != '(' || q-delim_begin > 16) {
                    p = q;
                    error("CXFMT102", "Invalid or unterminated raw string delimiter", begin, p);
                } else {
                    const std::string close = ")" + std::string(source.substr(delim_begin, q-delim_begin)) + "\"";
                    const auto end = source.find(close, q+1);
                    if (end == std::string_view::npos) {
                        p = size;
                        error("CXFMT102", "Unterminated raw string literal", begin, p);
                    } else {
                        p = end+close.size();
                        if (p < size && (ident_start(source[p]) || ucn(source, p))) p = identifier(source, p);
                    }
                }
            } else {
                const char delimiter = source[quote];
                p = quote+1;
                bool closed = false;
                while (p < size) {
                    if (source[p] == delimiter) { ++p; closed = true; break; }
                    if (newline_length(source, p)) break;
                    if (source[p] == '\\') {
                        ++p;
                        if (p < size) {
                            const auto n = newline_length(source, p);
                            p += n ? n : 1;
                        }
                    } else ++p;
                }
                if (!closed) error("CXFMT103", delimiter == '\'' ? "Unterminated character literal" : "Unterminated string literal", begin, p);
                else if (p < size && (ident_start(source[p]) || ucn(source, p))) p = identifier(source, p);
            }
            emit(Kind::literal, begin, p);
            continue;
        }
        if (digit(source[p]) || (source[p] == '.' && p+1 < size && digit(source[p+1]))) {
            p = number_end(source, p);
            emit(Kind::number, begin, p);
        } else if (ident_start(source[p]) || ucn(source, p)) {
            p = identifier(source, p);
            emit(Kind::word, begin, p);
        } else {
            p = punctuation_end(source, p);
            emit(Kind::punctuation, begin, p);
        }
    }
    protect_macro_calls(doc,source,style);
    report_delimiters(doc,source);
    return doc;
}
} // namespace cx::fmt::detail
