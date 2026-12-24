// SPDX-License-Identifier: Apache-2.0
#include "msvc_manifest_modules.hpp"
#include "cxlint.hpp"

#include <cctype>
#include <string>
#include <string_view>
#include <vector>

namespace cx::msvc {
namespace {
using cx::lint::Token;
using cx::lint::TokenKind;

struct Part { std::string_view text; std::size_t offset; };

bool word(const Token& t, std::string_view s) {
    return t.kind == TokenKind::identifier && t.text == s;
}
bool punct(const Token& t, char c) {
    return t.kind == TokenKind::punctuation && t.text.size() == 1 && t.text[0] == c;
}

[[noreturn]] void invalid(const char* message) {
    fail("msvc_modules_scan", message);
}

std::vector<Token> significant(const cx::lint::Lexed& lexed) {
    std::vector<Token> out;
    for (const auto& t : lexed.tokens)
        if (t.kind != TokenKind::comment) out.push_back(t);
    return out;
}

void validate_conditionals(const std::vector<Token>& ts) {
    int depth = 0;
    for (const auto& t : ts) {
        if (t.kind != TokenKind::directive) continue;
        auto s = t.text;
        std::size_t i = 0;
        while (i < s.size() && std::isspace(static_cast<unsigned char>(s[i]))) ++i;
        if (i < s.size() && s[i] == '#') ++i;
        while (i < s.size() && std::isspace(static_cast<unsigned char>(s[i]))) ++i;
        auto begin = i;
        while (i < s.size() && (std::isalpha(static_cast<unsigned char>(s[i])) || s[i] == '_')) ++i;
        auto op = s.substr(begin, i - begin);
        if (op == "if" || op == "ifdef" || op == "ifndef") ++depth;
        else if (op == "endif") {
            if (depth == 0) invalid("unmatched #endif while scanning module declarations");
            --depth;
        } else if ((op == "else" || op == "elif") && depth == 0)
            invalid("unmatched conditional directive while scanning module declarations");
    }
    if (depth) invalid("unterminated conditional while scanning module declarations");
}

std::string parse_name(const std::vector<Token>& ts, std::size_t& i, bool allow_partition,
                       std::size_t& begin, std::size_t& end) {
    if (i >= ts.size() || ts[i].kind != TokenKind::identifier)
        invalid("expected module name in module declaration");
    begin = ts[i].offset;
    std::string name(ts[i].text);
    end = ts[i].offset + ts[i].text.size();
    ++i;
    while (i + 1 < ts.size() && punct(ts[i], '.') && ts[i + 1].kind == TokenKind::identifier) {
        name += ".";
        name += ts[i + 1].text;
        end = ts[i + 1].offset + ts[i + 1].text.size();
        i += 2;
    }
    if (allow_partition && i < ts.size() && punct(ts[i], ':')) {
        name += ":";
        ++i;
        if (i >= ts.size() || ts[i].kind != TokenKind::identifier)
            invalid("expected module partition name");
        name += ts[i].text;
        end = ts[i].offset + ts[i].text.size();
        ++i;
        while (i + 1 < ts.size() && punct(ts[i], '.') && ts[i + 1].kind == TokenKind::identifier) {
            name += ".";
            name += ts[i + 1].text;
            end = ts[i + 1].offset + ts[i + 1].text.size();
            i += 2;
        }
    }
    return name;
}

bool terminator(const std::vector<Token>& ts, std::size_t i) {
    return i < ts.size() && punct(ts[i], ';');
}
} // namespace

Json scan_manifest_module(std::string_view source) {
    auto lexed = cx::lint::lex(source);
    if (lexed.error) fail("msvc_modules_scan", "byte " + std::to_string(lexed.error->offset) + ": " + lexed.error->message);
    auto ts = significant(lexed);
    validate_conditionals(ts);

    Json result = Json::object();
    result["module"] = nullptr;
    result["interface"] = false;
    result["partition"] = nullptr;
    result["imports"] = Json::array();
    result["headerImports"] = Json::array();
    result["globalModuleFragment"] = false;
    result["privateModuleFragment"] = false;
    result["declaration"] = nullptr;

    int moduleDeclarations = 0;
    for (std::size_t i = 0; i < ts.size();) {
        // Directives are opaque to the lexer. Reject declaration-looking tokens
        // under conditional compilation: their active branch cannot be known.
        if (ts[i].kind == TokenKind::directive) { ++i; continue; }
        std::size_t start = i;
        bool exported = false;
        if (word(ts[i], "export") && i + 1 < ts.size() &&
            (word(ts[i + 1], "module") || word(ts[i + 1], "import"))) {
            exported = true;
            ++i;
        }
        if (i >= ts.size() || (!word(ts[i], "module") && !word(ts[i], "import"))) {
            i = start + 1;
            continue;
        }
        bool isModule = word(ts[i], "module");
        auto keyword = i++;
        if (i < ts.size() && punct(ts[i], ';')) {
            if (!isModule || exported) { i++; continue; }
            result["globalModuleFragment"] = true;
            result["globalModuleFragmentOffset"] = ts[keyword].offset;
            ++i;
            continue;
        }
        if (i >= ts.size()) { i = start + 1; continue; }
        if (isModule) {
            if (i + 2 < ts.size() && punct(ts[i], ':') && word(ts[i+1], "private") && punct(ts[i+2], ';')) {
                if (exported) invalid("a private module fragment cannot be exported");
                result["privateModuleFragment"] = true;
                result["privateModuleFragmentOffset"] = ts[start].offset;
                i += 3;
                continue;
            }
            std::size_t nameBegin = 0, nameEnd = 0;
            auto name = parse_name(ts, i, true, nameBegin, nameEnd);
            if (!terminator(ts, i)) { i = start + 1; continue; }
            if (++moduleDeclarations > 1) invalid("ambiguous source has multiple module declarations");
            auto colon = name.find(':');
            std::string primary = colon == std::string::npos ? name : name.substr(0, colon);
            result["module"] = primary;
            result["partition"] = colon == std::string::npos ? Json(nullptr) : Json(name.substr(colon + 1));
            result["interface"] = exported;
            result["declaration"] = Json{{"offset", ts[start].offset}, {"length", ts[i].offset + ts[i].text.size() - ts[start].offset}, {"name", name}};
            ++i;
            continue;
        }

        // Import target can be a named module, a relative partition, or a
        // literal header. Header units need a descriptor to resolve compiler
        // identity; keep them separate from named module dependencies.
        if (punct(ts[i], '<')) {
            const auto begin = i++;
            while (i < ts.size() && !punct(ts[i], '>') && !punct(ts[i], ';')) ++i;
            if (i >= ts.size() || !punct(ts[i], '>')) invalid("unterminated header import");
            const auto finish = i++;
            if (!terminator(ts, i)) invalid("header import requires a semicolon");
            const auto header = source.substr(ts[begin].offset, ts[finish].offset + ts[finish].text.size() - ts[begin].offset);
            result["headerImports"].push_back(Json{{"header", header}, {"offset", ts[start].offset},
                {"length", ts[i].offset + ts[i].text.size() - ts[start].offset}, {"requiresHeaderUnitDescriptor", true}, {"exported", exported}});
            ++i;
            continue;
        }
        if (ts[i].kind == TokenKind::literal) {
            auto lit = ts[i++];
            if (!terminator(ts, i)) { i = start + 1; continue; }
            result["headerImports"].push_back(Json{{"header", lit.text}, {"offset", ts[start].offset},
                {"length", ts[i].offset + ts[i].text.size() - ts[start].offset},
                {"requiresHeaderUnitDescriptor", true}, {"exported", exported}});
            ++i;
            continue;
        }
        std::size_t targetBegin = 0, targetEnd = 0;
        auto target = parse_name(ts, i, true, targetBegin, targetEnd);
        if (!terminator(ts, i)) { i = start + 1; continue; }
        std::string resolved = target;
        if (!target.empty() && target[0] == ':') {
            auto current = result["module"];
            if (current.is_null()) invalid("relative partition import requires a module declaration");
            resolved = current.get<std::string>() + target;
        }
        result["imports"].push_back(Json{{"name", target}, {"resolved", resolved},
            {"offset", ts[start].offset}, {"length", ts[i].offset + ts[i].text.size() - ts[start].offset},
            {"exported", exported}});
        ++i;
    }
    return result;
}
} // namespace cx::msvc
