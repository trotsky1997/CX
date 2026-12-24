// SPDX-License-Identifier: Apache-2.0
#include "catalog_collect.hpp"

#include <algorithm>
#include <cctype>
#include <string>
#include <vector>

namespace cx::upstream_native {
namespace {
struct Token {
    enum Kind { word, quoted, punctuation } kind;
    string value;
};

std::vector<Token> lex(const string& source) {
    std::vector<Token> out;
    for (std::size_t i = 0; i < source.size();) {
        unsigned char c = static_cast<unsigned char>(source[i]);
        if (std::isspace(c)) { ++i; continue; }
        if (source[i] == '-' && i + 1 < source.size() && source[i + 1] == '-') {
            i += 2;
            if (i + 1 < source.size() && source[i] == '[' && source[i + 1] == '[') {
                i += 2;
                while (i + 1 < source.size() && !(source[i] == ']' && source[i + 1] == ']')) ++i;
                i = std::min(source.size(), i + 2);
            } else while (i < source.size() && source[i] != '\n') ++i;
            continue;
        }
        if (source[i] == '\'' || source[i] == '"') {
            char quote = source[i++]; string value; bool closed = false;
            while (i < source.size()) {
                char ch = source[i++];
                if (ch == quote) { closed = true; break; }
                if (ch == '\\' && i < source.size()) {
                    char escaped = source[i++];
                    if (escaped == 'n') value += '\n';
                    else if (escaped == 'r') value += '\r';
                    else if (escaped == 't') value += '\t';
                    else value += escaped;
                } else value += ch;
            }
            if (closed) out.push_back({Token::quoted, std::move(value)});
            else out.push_back({Token::punctuation, "?"});
            continue;
        }
        if (std::isalpha(c) || source[i] == '_') {
            std::size_t begin = i++;
            while (i < source.size() && (std::isalnum(static_cast<unsigned char>(source[i])) || source[i] == '_')) ++i;
            out.push_back({Token::word, source.substr(begin, i - begin)});
            continue;
        }
        out.push_back({Token::punctuation, source.substr(i++, 1)});
    }
    return out;
}

bool symbol(const Token& t, const string& value) {
    return t.kind == Token::punctuation && t.value == value;
}
bool keyword(const Token& t, const string& value) {
    return t.kind == Token::word && t.value == value;
}
bool literal(const std::vector<Token>& arg, string& value) {
    if (arg.size() != 1 || arg.front().kind != Token::quoted) return false;
    value = arg.front().value;
    return true;
}
string raw(const std::vector<Token>& arg) {
    string s;
    for (const auto& t : arg) s += t.kind == Token::quoted ? "\"" + t.value + "\"" : t.value;
    return s;
}

// Conditions are retained as expressions. An empty expression means unconditional.
string conjunction(const string& a, const string& b) {
    if (a.empty()) return b;
    if (b.empty()) return a;
    return "(" + a + ") and (" + b + ")";
}
string negate(const string& a) { return "not (" + a + ")"; }
string disjunction(const string& a, const string& b) {
    if (a.empty()) return b;
    return "(" + a + ") or (" + b + ")";
}
string platform_expression(const std::vector<Token>& expression) {
    if (expression.size() < 4 || !keyword(expression[0], "is_plat") ||
        !symbol(expression[1], "(") || !symbol(expression.back(), ")")) return {};
    for (std::size_t i = 2; i + 1 < expression.size(); ++i) {
        if ((i - 2) % 2 == 0) {
            if (expression[i].kind != Token::quoted) return {};
        } else if (!symbol(expression[i], ",")) return {};
    }
    if ((expression.size() - 3) % 2 == 0) return {};
    return raw(expression);
}

struct Call {
    string name;
    std::vector<std::vector<Token>> args;
    string condition;
    bool unsupported = false;
};
struct Block {
    string kind;
    string previous;
    string branch;
    bool unsupported = false;
    bool had_else = false;
};

std::vector<Call> calls(const string& text) {
    const auto tokens = lex(text);
    std::vector<Call> found;
    std::vector<Block> blocks;
    for (std::size_t i = 0; i < tokens.size(); ++i) {
        const auto& t = tokens[i];
        if (keyword(t, "if") || keyword(t, "elseif")) {
            std::size_t end = i + 1;
            while (end < tokens.size() && !keyword(tokens[end], "then") && !keyword(tokens[end], "end")) ++end;
            if (end == tokens.size() || !keyword(tokens[end], "then")) {
                blocks.push_back({"unknown", {}, {}, true});
                continue;
            }
            std::vector<Token> expression(tokens.begin() + i + 1, tokens.begin() + end);
            string platform = platform_expression(expression);
            if (keyword(t, "if")) {
                blocks.push_back({"if", platform, platform, platform.empty()});
            } else if (!blocks.empty() && blocks.back().kind == "if" && !blocks.back().had_else) {
                auto& block = blocks.back();
                block.unsupported = block.unsupported || platform.empty();
                block.branch = conjunction(negate(block.previous), platform);
                block.previous = disjunction(block.previous, platform);
            } else {
                blocks.push_back({"unknown", {}, {}, true});
            }
            i = end;
            continue;
        }
        if (keyword(t, "else")) {
            if (!blocks.empty() && blocks.back().kind == "if") {
                auto& block = blocks.back();
                block.unsupported = block.unsupported || block.had_else || block.previous.empty();
                block.had_else = true;
                block.branch = negate(block.previous);
            }
            continue;
        }
        if (keyword(t, "for") || keyword(t, "while") || keyword(t, "function") || keyword(t, "repeat")) {
            blocks.push_back({t.value, {}, {}, true});
            continue;
        }
        if (keyword(t, "do")) {
            if (blocks.empty() || (blocks.back().kind != "for" && blocks.back().kind != "while"))
                blocks.push_back({"do", {}, {}, true});
            continue;
        }
        if (keyword(t, "end") || keyword(t, "until")) {
            if (!blocks.empty()) blocks.pop_back();
            continue;
        }
        if (t.kind != Token::word || i + 1 >= tokens.size() || !symbol(tokens[i + 1], "(") ||
            (t.value != "add_versions" && t.value != "set_description" && t.value != "set_license" &&
             t.value != "add_deps" && t.value != "add_urls")) continue;
        Call call{t.value, {}, {}, false};
        for (const auto& block : blocks) {
            call.unsupported = call.unsupported || block.unsupported;
            call.condition = conjunction(call.condition, block.branch);
        }
        std::vector<Token> arg;
        int depth = 0;
        bool ended = false;
        for (std::size_t j = i + 2; j < tokens.size(); ++j) {
            const auto& x = tokens[j];
            if (symbol(x, "(") || symbol(x, "{") || symbol(x, "[")) { ++depth; arg.push_back(x); }
            else if (symbol(x, ")") || symbol(x, "}") || symbol(x, "]")) {
                if (!depth && symbol(x, ")")) {
                    if (!arg.empty()) call.args.push_back(std::move(arg));
                    ended = true;
                    i = j;
                    break;
                }
                if (depth > 0) --depth;
                arg.push_back(x);
            } else if (symbol(x, ",") && !depth) {
                call.args.push_back(std::move(arg));
                arg.clear();
            } else arg.push_back(x);
        }
        if (ended) found.push_back(std::move(call));
    }
    return found;
}

bool package_path(const string& path, string& name) {
    const string prefix = "packages/";
    const string suffix = "/xmake.lua";
    if (!path.starts_with(prefix) || !path.ends_with(suffix)) return false;
    auto slash = path.find('/', prefix.size());
    if (slash == string::npos || slash == prefix.size() || slash + 1 >= path.size() - suffix.size()) return false;
    name = path.substr(slash + 1, path.size() - slash - 1 - suffix.size());
    return name.find('/') == string::npos && !name.empty();
}

struct Version { string version; string hash; string condition; };
struct Declaration { string value; string condition; };
} // namespace

CollectionResult collect_xmake(const CollectionInput& input, const Bounds& bounds) {
    CollectionBuilder builder(input, "xmake", bounds);
    for (const auto& [path, text] : input.documents) {
        string name;
        if (!package_path(path, name)) continue;
        const auto parsed = calls(text);
        std::vector<Version> versions;
        std::vector<Declaration> deps, urls;
        std::vector<string> unsupported;
        Json conditional_metadata = Json::array();
        string description, license;
        bool conditional = false;
        for (const auto& call : parsed) {
            conditional = conditional || !call.condition.empty() || call.unsupported;
            if (call.unsupported) {
                builder.issue(path, "xmake_dynamic_condition", call.name + " occurs in an unsupported control block");
                unsupported.push_back(call.name + " in unsupported control block");
                continue;
            }
            if (call.name == "add_versions") {
                string version, hash;
                if (call.args.size() == 2 && literal(call.args[0], version) && literal(call.args[1], hash)) {
                    versions.push_back({version, hash, call.condition});
                } else {
                    builder.issue(path, "xmake_dynamic_version", "add_versions contains a non-literal or unsupported argument");
                    unsupported.push_back("add_versions(" + (call.args.empty() ? string{} : raw(call.args[0])) + ")");
                }
            } else if (call.name == "set_description" || call.name == "set_license") {
                string value;
                if (call.args.size() == 1 && literal(call.args[0], value)) {
                    if (call.condition.empty()) (call.name == "set_description" ? description : license) = value;
                    else conditional_metadata.push_back({{"name", call.name}, {"value", value}, {"condition", call.condition}});
                } else {
                    builder.issue(path, "xmake_dynamic_metadata", call.name + " contains a non-literal argument");
                    unsupported.push_back(call.name + "(" + (call.args.empty() ? string{} : raw(call.args[0])) + ")");
                }
            } else {
                auto& dst = call.name == "add_deps" ? deps : urls;
                for (const auto& arg : call.args) {
                    string value;
                    if (literal(arg, value)) dst.push_back({std::move(value), call.condition});
                    else {
                        unsupported.push_back(call.name + "(" + raw(arg) + ")");
                        builder.issue(path, "xmake_dynamic_declaration", call.name + " contains a non-literal argument");
                    }
                }
            }
        }
        if (versions.empty()) {
            builder.issue(path, "xmake_no_static_versions", "No statically readable add_versions declaration was found");
            continue;
        }
        for (const auto& version : versions) {
            Json dependencies = Json::array();
            for (const auto& dep : deps) {
                Json item = {{"name", dep.value}, {"requirement", ""}, {"role", "runtime"}};
                if (!dep.condition.empty()) item["condition"] = dep.condition;
                dependencies.push_back(std::move(item));
            }
            std::vector<string> literal_urls;
            Json conditional_urls = Json::array();
            for (const auto& url : urls) {
                if (url.condition.empty()) literal_urls.push_back(url.value);
                else conditional_urls.push_back({{"url", url.value}, {"condition", url.condition}});
            }
            Json metadata = {{"description", description}, {"license", license}, {"urls", literal_urls},
                             {"conditional_urls", conditional_urls}, {"conditional_metadata", conditional_metadata},
                             {"version_hashes", Json::object()}, {"raw_unsupported", unsupported},
                             {"conditional_declarations_present", conditional}};
            metadata["version_hashes"][version.version] = version.hash;
            Json variant = Json::object();
            if (!version.condition.empty()) variant["condition"] = version.condition;
            builder.add(name, version.version, name + "@" + version.version, Json::object(),
                        std::move(variant), std::move(dependencies), std::move(metadata), path);
        }
    }
    return builder.finish("explicit xmake recipe documents", false);
}

} // namespace cx::upstream_native
