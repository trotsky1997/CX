// SPDX-License-Identifier: Apache-2.0
#include "homebrew.hpp"
#include "package_registry.hpp"
#include <algorithm>
#include <charconv>
#include <regex>
#include <set>
#include <sstream>

namespace cx {
namespace {
const std::set<string> &declaration_names() {
    static const std::set<string> names = {
        "depends_on", "uses_from_macos", "url", "sha256", "mirror", "version", "desc",
        "homepage", "license", "revision", "version_scheme", "root_url", "manifest_sha256",
        "rebuild", "stable", "bottle", "patch", "disable!", "deprecate!", "on_linux",
        "on_macos", "on_arm", "on_intel", "def", "test", "resource", "head", "livecheck",
        "service", "caveats"};
    return names;
}

bool word_character(unsigned char c) {
    return (c >= 'a' && c <= 'z') || (c >= 'A' && c <= 'Z') ||
           (c >= '0' && c <= '9') || c == '_';
}

// Only scan declaration tokens outside quoted strings. An unsupported wrapper
// or logical guard must not silently hide a dependency or a download URL.
bool declaration_reference(const string &text) {
    char quote = 0;
    bool escaped = false;
    for (size_t pos = 0; pos < text.size(); ++pos) {
        char c = text[pos];
        if (quote) {
            if (escaped)
                escaped = false;
            else if (c == '\\')
                escaped = true;
            else if (c == quote)
                quote = 0;
        } else if (c == '"' || c == '\'')
            quote = c;
        else if (word_character(static_cast<unsigned char>(c))) {
            auto first = pos;
            while (pos + 1 < text.size() &&
                   (word_character(static_cast<unsigned char>(text[pos + 1])) ||
                    text[pos + 1] == '!' || text[pos + 1] == '?'))
                ++pos;
            if (declaration_names().contains(text.substr(first, pos - first + 1)))
                return true;
        }
    }
    return false;
}

string uncomment(const string &line) {
    char quote = 0;
    bool escaped = false;
    for (size_t pos = 0; pos < line.size(); ++pos) {
        char c = line[pos];
        if (quote) {
            if (escaped)
                escaped = false;
            else if (c == '\\')
                escaped = true;
            else if (c == quote)
                quote = 0;
        } else if (c == '"' || c == '\'')
            quote = c;
        else if (c == '#')
            return trim(line.substr(0, pos));
    }
    return trim(line);
}

bool opaque_block(const string &text) {
    static const std::regex block(
        R"(^do([ \t]*\|[ \t]*([A-Za-z_][A-Za-z0-9_]*([ \t]*,[ \t]*[A-Za-z_][A-Za-z0-9_]*)*)?[ \t]*\|)?$)");
    return std::regex_match(text, block);
}

bool control_statement(const string &text) {
    for (string word : {"if", "unless", "case", "while", "until", "for", "begin", "else",
                        "elsif", "when", "rescue", "ensure", "class", "module"}) {
        if (!text.starts_with(word))
            continue;
        if (text.size() == word.size())
            return true;
        auto next = static_cast<unsigned char>(text[word.size()]);
        if (!((next >= 'a' && next <= 'z') || (next >= 'A' && next <= 'Z') ||
              (next >= '0' && next <= '9') || next == '_'))
            return true;
    }
    return false;
}

// Parentheses around literal arguments do not make a declaration dynamic.
// Strip only a complete call to a recognized declaration, then let the same
// literal parser validate its arguments. Trailing control flow is rejected.
string literal_call(string text) {
    auto end = text.find_first_of("( \t");
    if (end == string::npos)
        return text;
    auto name = text.substr(0, end);
    static const std::set<string> declarations = {
        "depends_on", "uses_from_macos", "url", "sha256", "mirror", "version", "desc",
        "homepage", "license", "revision", "version_scheme", "root_url", "manifest_sha256",
        "rebuild", "disable!", "deprecate!"};
    if (!declarations.contains(name))
        return text;
    auto opening = text.find_first_not_of(" \t", end);
    if (opening == string::npos || text[opening] != '(')
        return text;
    size_t depth = 0;
    char quote = 0;
    bool escaped = false;
    for (size_t pos = opening; pos < text.size(); ++pos) {
        char c = text[pos];
        if (quote) {
            if (escaped)
                escaped = false;
            else if (c == '\\')
                escaped = true;
            else if (c == quote)
                quote = 0;
            continue;
        }
        if (c == '"' || c == '\'')
            quote = c;
        else if (c == '(')
            ++depth;
        else if (c == ')' && --depth == 0) {
            auto tail = trim(text.substr(pos + 1));
            if (!tail.empty() && !tail.starts_with('#'))
                fail("recipe", "dynamic Homebrew declarations require a formula JSON snapshot");
            return name + " " + text.substr(opening + 1, pos - opening - 1);
        }
    }
    fail("recipe", "unterminated Homebrew declaration " + name);
}

string quoted(string &rest, const string &field) {
    rest = trim(rest);
    if (rest.empty() || (rest.front() != '"' && rest.front() != '\''))
        fail("recipe", "expected a literal Homebrew " + field);
    auto end = rest.find(rest.front(), 1);
    if (end == string::npos)
        fail("recipe", "unterminated Homebrew " + field);
    auto value = rest.substr(1, end - 1);
    if (value.contains('\\') || value.contains("#{"))
        fail("recipe", "computed Homebrew " + field);
    rest = trim(rest.substr(end + 1));
    return value;
}
string literal(string &rest, const string &field) {
    auto value = quoted(rest, field);
    if (!rest.empty())
        fail("recipe", "computed Homebrew " + field);
    return value;
}

void keyword_arguments(string rest, const string &field, const std::set<string> &allowed) {
    std::set<string> seen;
    rest = trim(rest);
    while (!rest.empty()) {
        auto colon = rest.find(':');
        auto key = trim(rest.substr(0, colon));
        if (colon == string::npos || !allowed.contains(key) || !seen.insert(key).second)
            fail("recipe", "unsupported Homebrew " + field + " keyword argument");
        rest = trim(rest.substr(colon + 1));
        if (rest.starts_with('"') || rest.starts_with('\''))
            (void)quoted(rest, field);
        else if (rest.starts_with(':')) {
            size_t end = 1;
            while (end < rest.size() && word_character(static_cast<unsigned char>(rest[end])))
                ++end;
            if (end == 1)
                fail("recipe", "expected a literal Homebrew " + field + " symbol");
            rest = trim(rest.substr(end));
        } else
            fail("recipe", "expected a literal Homebrew " + field + " keyword value");
        if (rest.empty())
            return;
        if (!rest.starts_with(','))
            fail("recipe", "computed Homebrew " + field + " keyword arguments");
        rest = trim(rest.substr(1));
    }
}
int decimal(const string &text) {
    int n = 0;
    auto end = text.data() + text.size();
    auto [ptr, ec] = std::from_chars(text.data(), end, n);
    if (ec != std::errc{} || ptr != end || n < 0)
        fail("recipe", "invalid Homebrew revision");
    return n;
}
string inferred_version(string url) {
    url.resize(std::min(url.size(), url.find('?')));
    url.erase(0, url.rfind('/') + 1);
    for (string ext : {".tar.gz", ".tar.xz", ".tar.bz2", ".tar.zst", ".tgz", ".zip"})
        if (url.ends_with(ext)) {
            url.resize(url.size() - ext.size());
            break;
        }
    static const std::regex version(R"((^|[-_])v?([0-9]{1,10}([.][0-9]{1,10}){1,4})$)");
    std::smatch m;
    if (url.size() > 256 || !std::regex_search(url, m, version))
        fail("recipe", "declare a literal stable version in the Homebrew formula");
    return m[2];
}
void bottle_statement(Json &bottle, const string &field, string value) {
    if (field == "rebuild") {
        bottle["rebuild"] = decimal(value);
        return;
    }
    if (field == "manifest_sha256") {
        bottle[field] = literal(value, field);
        return;
    }
    if (field == "root_url") {
        bottle["root_url"] = literal(value, field);
        return;
    }
    if (field != "sha256")
        fail("recipe", "unsupported Homebrew bottle declaration " + field +
                           ". Provide a formula JSON snapshot.");
    string cellar;
    if (value.starts_with("cellar:")) {
        auto comma = value.find(',');
        if (comma == string::npos)
            fail("recipe", "invalid Homebrew bottle declaration");
        cellar = trim(value.substr(7, comma - 7));
        if (cellar.starts_with('"') || cellar.starts_with('\''))
            cellar = literal(cellar, "bottle cellar");
        else if (cellar != ":any" && cellar != ":any_skip_relocation")
            fail("recipe", "expected a literal Homebrew bottle cellar");
        value = trim(value.substr(comma + 1));
    }
    auto split = value.find(':');
    auto tag = trim(value.substr(0, split));
    if (split == string::npos || tag.empty() || tag.size() > 64 ||
        tag.find_first_not_of("abcdefghijklmnopqrstuvwxyz0123456789_") != string::npos)
        fail("recipe", "invalid Homebrew bottle tag");
    value = trim(value.substr(split + 1));
    auto sha = literal(value, "bottle checksum");
    if (bottle["files"].contains(tag))
        fail("recipe", "duplicate Homebrew bottle tag");
    bottle["files"][tag] = {{"sha256", sha}, {"cellar", cellar}};
}
void dependency(Json &out, const string &field, string tail) {
    if (tail.starts_with(':')) {
        if (tail == ":linux" || tail == ":macos")
            out["requirements"].push_back({{"name", tail.substr(1)}});
        else if (tail == ":arch => :arm64" || tail == ":arch => :x86_64")
            out["requirements"].push_back({{"name", "arch"}, {"version", tail.substr(10)}});
        else
            fail("recipe", "unsupported platform requirement in tap");
        return;
    }
    auto name = quoted(tail, field);
    if (tail.starts_with('#'))
        tail.clear();
    if (field == "uses_from_macos") {
        string role;
        if (tail.starts_with("=> :build") || tail.starts_with("=> :test")) {
            auto end = tail.find_first_of(", \t", 4);
            role = tail.substr(4, end - 4);
            if (role != "build" && role != "test")
                fail("recipe", "unsupported uses_from_macos dependency role");
            tail = end == string::npos ? "" : trim(tail.substr(end));
        }
        if (!tail.empty()) {
            if (!tail.starts_with(',') || trim(tail.substr(1)).empty())
                fail("recipe", "unsupported uses_from_macos condition");
            keyword_arguments(tail.substr(1), field, {"since"});
        }
        if (role.empty())
            out[field].push_back(name);
        else
            out[field].push_back({{name, role}});
        return;
    }
    string list = "dependencies";
    if (tail == "=> :build" || tail == "=> :test" || tail == "=> :recommended" ||
        tail == "=> :optional")
        list = tail.substr(4) + "_dependencies";
    else if (tail == "=> :no_linkage")
        out["no_linkage_dependencies"].push_back(name);
    else if (!tail.empty())
        fail("recipe", "computed Homebrew dependency, provide the JSON formula instead");
    out[list].push_back(name);
}
} // namespace

// Recognize the literal declarations in a conventional tap. Treat install,
// test, HEAD and resource blocks as opaque. This never starts a Ruby process.
Json tap_formula(const Registry &reg, const string &file, const string &name,
                 const Machine &target) {
    auto raw = catalog_document(reg, file, {}, 1024 * 1024);
    Json out = {{"name", name},
                {"ruby_source_path", file},
                {"ruby_source_checksum", {{"sha256", hash(raw)}}}};
    Json stable = Json::object(), bottle = Json::object(), patch = Json::object();
    string version;
    std::istringstream lines(raw);
    bool declared = false;
    size_t indent = 0;
    struct Scope {
        size_t indentation;
        string kind;
    };
    std::vector<Scope> stack;
    for (string line; std::getline(lines, line);) {
        auto text = uncomment(line);
        if (text.empty() || text.starts_with('#'))
            continue;
        auto depth = line.find_first_not_of(" \t");
        if (!declared) {
            if (!text.starts_with("class ") || !text.ends_with(" < Formula"))
                fail("recipe", "expected a Homebrew Formula class");
            declared = true;
            indent = depth;
            continue;
        }
        while (!stack.empty() && depth <= stack.back().indentation) {
            if (stack.back().kind == "patch")
                out["patches"].push_back(std::move(patch));
            stack.pop_back();
        }
        if (text == "end")
            continue;
        if (depth <= indent)
            fail("recipe", "Homebrew declarations must be indented inside one Formula class");
        if (!stack.empty() && stack.back().kind == "skip")
            continue;
        if (stack.size() >= 32 || text.size() > 8192)
            fail("recipe", "Homebrew declaration exceeds the parser limit");
        if (control_statement(text))
            fail("recipe", "dynamic Homebrew declarations require a formula JSON snapshot");
        text = literal_call(std::move(text));
        auto space = text.find_first_of(" \t");
        auto field = text.substr(0, space);
        string value = space == string::npos ? "" : trim(text.substr(space + 1));
        if (!declaration_names().contains(field) && declaration_reference(text))
            fail("recipe", "dynamic Homebrew declarations require a formula JSON snapshot");
        if (field == "def") {
            stack.push_back({depth, "skip"});
            continue;
        }
        if (field == "test" || field == "resource" || field == "head" ||
            field == "livecheck" || field == "service" || field == "caveats") {
            if (field == "resource")
                (void)quoted(value, field);
            if (opaque_block(value))
                stack.push_back({depth, "skip"});
            else if (field == "head" && (value.starts_with('"') || value.starts_with('\''))) {
                (void)quoted(value, field);
                if (!value.empty()) {
                    if (!value.starts_with(',') || trim(value.substr(1)).empty())
                        fail("recipe", "computed Homebrew head declaration");
                    keyword_arguments(value.substr(1), field, {"branch", "tag", "revision", "using"});
                }
            } else
                fail("recipe", "unsupported Homebrew opaque block header " + field +
                                   ". Provide a formula JSON snapshot.");
            continue;
        }
        if (field.starts_with("on_") && value == "do") {
            bool active = field == "on_linux"   ? target.os == "linux"
                          : field == "on_macos" ? target.os == "macos"
                          : field == "on_arm"   ? target.arch == "aarch64"
                          : field == "on_intel" ? target.arch == "x86_64"
                                                : false;
            if (field != "on_linux" && field != "on_macos" && field != "on_arm" &&
                field != "on_intel")
                fail("recipe", "unsupported Homebrew platform block " + field);
            stack.push_back({depth, active ? "platform" : "skip"});
            continue;
        }
        if (field == "stable" || field == "bottle") {
            if (value != "do")
                fail("recipe", "computed Homebrew block " + field);
            stack.push_back({depth, field});
            continue;
        }
        if (field == "patch") {
            if (value != "do" && value != ":p0 do" && value != ":p1 do")
                fail("recipe", "unsupported Homebrew patch declaration");
            patch = {{"strip", value == ":p0 do" ? "p0" : "p1"}};
            stack.push_back({depth, "patch"});
            continue;
        }
        if (!stack.empty() && stack.back().kind == "bottle") {
            bottle_statement(bottle, field, value);
            continue;
        }
        if (!stack.empty() && stack.back().kind == "patch") {
            if (field != "url" && field != "sha256")
                fail("recipe", "unsupported Homebrew patch block");
            patch[field] = literal(value, field);
            continue;
        }
        if (field == "depends_on" || field == "uses_from_macos")
            dependency(out, field, value);
        else if (field == "url" || field == "sha256" || field == "mirror" || field == "version") {
            auto scalar = literal(value, field);
            if (field == "version")
                version = scalar;
            else if (field == "mirror")
                stable["mirrors"].push_back(scalar);
            else {
                string key = field == "sha256" ? "checksum" : "url";
                if (stable.contains(key))
                    fail("recipe", "duplicate Homebrew " + field);
                stable[key] = scalar;
            }
        } else if (field == "desc" || field == "homepage" || field == "license") {
            out[field] = literal(value, field);
        } else if (field == "revision" || field == "version_scheme")
            out[field] = decimal(value);
        else if (field == "disable!" || field == "deprecate!") {
            keyword_arguments(value, field, {"date", "because", "replacement_formula", "replacement_cask"});
            out[field == "disable!" ? "disabled" : "deprecated"] = true;
        }
        else
            fail("recipe", "unsupported Homebrew declaration " + field +
                               ". Provide a formula JSON snapshot.");
    }
    if (!declared || !stable.contains("url") || !stable.contains("checksum"))
        fail("recipe", "incomplete Homebrew source declarations in " + file);
    if (version.empty())
        version = inferred_version(stable.at("url"));
    out["versions"]["stable"] = version;
    out["urls"]["stable"] = stable;
    if (bottle.contains("files")) {
        auto root = bottle.value("root_url", "https://ghcr.io/v2/homebrew/core");
        auto repository = name;
        std::replace(repository.begin(), repository.end(), '@', '/');
        for (auto &[_, item] : bottle["files"].items())
            item["url"] =
                root + "/" + repository + "/blobs/sha256:" + item.at("sha256").get<string>();
        out["bottle"]["stable"] = std::move(bottle);
    }
    return out;
}
} // namespace cx
