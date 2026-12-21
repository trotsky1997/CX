// SPDX-License-Identifier: Apache-2.0
#include "homebrew.hpp"
#include "package_registry.hpp"
#include <algorithm>
#include <charconv>
#include <regex>
#include <sstream>

namespace cx {
namespace {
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
    if (field == "rebuild")
        bottle["rebuild"] = decimal(value);
    if (field == "manifest_sha256")
        bottle[field] = quoted(value, field);
    if (field == "root_url")
        bottle["root_url"] = quoted(value, field);
    if (field != "sha256")
        return;
    string cellar;
    if (value.starts_with("cellar:")) {
        auto comma = value.find(',');
        if (comma == string::npos)
            fail("recipe", "invalid Homebrew bottle declaration");
        cellar = trim(value.substr(7, comma - 7));
        value = trim(value.substr(comma + 1));
    }
    auto split = value.find(':');
    auto tag = trim(value.substr(0, split));
    if (split == string::npos || tag.empty() || tag.size() > 64 ||
        tag.find_first_not_of("abcdefghijklmnopqrstuvwxyz0123456789_") != string::npos)
        fail("recipe", "invalid Homebrew bottle tag");
    value = trim(value.substr(split + 1));
    auto sha = quoted(value, "bottle checksum");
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
        if (tail.empty() || tail.starts_with(", since:"))
            out[field].push_back(name);
        else if (tail == "=> :build" || tail == "=> :test")
            out[field].push_back({{name, tail.substr(4)}});
        else
            fail("recipe", "unsupported uses_from_macos condition");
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
        auto text = trim(line);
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
        if (text == "end" || depth <= indent || (!stack.empty() && stack.back().kind == "skip"))
            continue;
        if (stack.size() >= 32 || text.size() > 8192)
            fail("recipe", "Homebrew declaration exceeds the parser limit");
        auto space = text.find_first_of(" \t");
        auto field = text.substr(0, space);
        string value = space == string::npos ? "" : trim(text.substr(space + 1));
        if (field == "def" || field == "test" || field == "resource" || field == "head" ||
            field == "livecheck" || field == "service" || field == "caveats") {
            if (field == "def" || text.ends_with(" do"))
                stack.push_back({depth, "skip"});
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
            patch[field] = quoted(value, field);
            continue;
        }
        if (field == "depends_on" || field == "uses_from_macos")
            dependency(out, field, value);
        else if (field == "url" || field == "sha256" || field == "mirror" || field == "version") {
            auto literal = quoted(value, field);
            if (!value.empty() && !value.starts_with('#'))
                fail("recipe", "computed Homebrew " + field);
            if (field == "version")
                version = literal;
            else if (field == "mirror")
                stable["mirrors"].push_back(literal);
            else {
                string key = field == "sha256" ? "checksum" : "url";
                if (stable.contains(key))
                    fail("recipe", "duplicate Homebrew " + field);
                stable[key] = literal;
            }
        } else if (field == "desc" || field == "homepage" || field == "license") {
            if (value.starts_with('"') || value.starts_with('\''))
                out[field] = quoted(value, field);
        } else if (field == "revision" || field == "version_scheme")
            out[field] = decimal(value);
        else if (field == "disable!" || field == "deprecate!")
            out[field == "disable!" ? "disabled" : "deprecated"] = true;
        else if (field == "if" || field == "unless" || field == "case" || text.ends_with(" do") ||
                 field.starts_with("depends_on") || field.starts_with("url("))
            fail("recipe", "dynamic Homebrew declarations require a formula JSON snapshot");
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
