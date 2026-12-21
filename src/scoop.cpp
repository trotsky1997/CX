// SPDX-License-Identifier: Apache-2.0
#include "windows_catalog.hpp"
#include <algorithm>

namespace cx::winfeed {
namespace {
constexpr size_t limit = 8u * 1024 * 1024;
Json manifest(const Registry &r, const string &rel) {
    auto value = Json::parse(catalog_document(r, rel), nullptr, false);
    if (!value.is_object() || text(value, "version").empty())
        fail("catalog", "expected a Scoop app manifest in " + rel);
    return value;
}
string license(const Json &m) {
    if (auto it = m.find("license"); it != m.end() && it->is_object())
        return text(*it, "identifier");
    return text(m, "license");
}

Json index(const Registry &r, const string &query) {
    Json rows = Json::array();
    auto add = [&](string rel, bool read) {
        if (!rel.starts_with("bucket/") || !rel.ends_with(".json") || rel == "bucket/index.json")
            return;
        auto name = rel.substr(7, rel.size() - 12);
        if (!component(name))
            return;
        Json item = {{"name", name}};
        if (read) {
            auto m = manifest(r, rel);
            item["latest_version"] = m.at("version");
            item["license"] = license(m);
            item["description"] = text(m, "description");
        }
        if (contains(name, query) || contains(text(item, "description"), query))
            rows.push_back(std::move(item));
    };
    if (r.documents || !r.directory.empty()) {
        for (auto &rel : paths(r, "bucket/", ".json"))
            add(rel, true);
        return rows;
    }
    auto url = text(r.provenance, "url");
    bool main = url == "https://raw.githubusercontent.com/ScoopInstaller/Main/master";
    string api =
        main ? "https://api.github.com/repos/ScoopInstaller/Main/git/trees/master?recursive=1" : "";
    auto value = Json::parse(catalog_document(r, "bucket/index.json", api, limit), nullptr, false);
    if (value.is_object()) {
        if (value.value("truncated", false) || !value.contains("tree"))
            fail("catalog", "incomplete Scoop bucket index");
        value = value.at("tree").get<Json>();
    }
    if (!value.is_array())
        fail("catalog", "expected a Scoop bucket directory");
    for (auto &entry : value) {
        string file;
        if (entry.is_string())
            file = entry.get<string>();
        else if (entry.is_object() && text(entry, "type") != "tree")
            file = text(entry, "path");
        if (component(file))
            file = "bucket/" + file;
        add(file, false);
    }
    return rows;
}

Json dependencies(const Json &m) {
    Json deps = Json::array();
    if (!m.contains("depends"))
        return deps;
    for (auto &spec : strings(m.at("depends"))) {
        auto slash = spec.find('/');
        auto id = spec.substr(slash == string::npos ? 0 : slash + 1);
        if (!component(id))
            fail("catalog", "invalid Scoop dependency");
        Json edge = {{"name", id}, {"role", "runtime"}};
        if (slash != string::npos)
            edge["bucket"] = spec.substr(0, slash);
        deps.push_back(std::move(edge));
    }
    return deps;
}
} // namespace

Json scoop(const Registry &r, const string &name, const string &at, const Machine &target,
           bool list) {
    if (list)
        return index(r, name);
    auto stem = lower(name);
    if ((r.documents || !r.directory.empty()) && !catalog_has(r, "bucket/" + stem + ".json")) {
        for (auto &rel : paths(r, "bucket/", ".json"))
            if (lower(rel) == "bucket/" + stem + ".json") {
                stem = rel.substr(7, rel.size() - 12);
                break;
            }
    }
    auto file = "bucket/" + stem + ".json";
    auto m = manifest(r, file);
    auto row = detail(r, name, at, {text(m, "version")}, target);
    auto &info = row["scoop"];
    info["manifest"] = file;
    info["manifestSha256"] = hash(m.dump());
    row["homepage"] = text(m, "homepage");
    row["description"] = text(m, "description");
    row["license"] = license(m);
    auto arch = target.arch == "aarch64" ? "arm64" : target.arch == "x86_64" ? "64bit" : "32bit";
    if (m.contains("architecture")) {
        const auto &choices = m.at("architecture");
        if (!choices.is_object())
            fail("catalog", "invalid Scoop architecture map");
        info["architectures"] = Json::array();
        for (const auto &[key, _] : choices.items())
            info["architectures"].push_back(key);
        if (!choices.contains(arch)) {
            row["recipeWarning"] = "no Scoop artifact for " + string(arch);
            return row;
        }
        auto selected = choices.at(arch);
        if (!selected.is_object())
            fail("catalog", "invalid Scoop artifact");
        m.update(selected);
        info["selectedArchitecture"] = arch;
    }
    info["dependencies"] = dependencies(m);
    if (m.contains("bin"))
        info["bin"] = m.at("bin");
    if (!windows(target, row))
        return row;
    for (auto field : {"installer", "pre_install", "post_install"}) {
        if (m.contains(field)) {
            row["recipeWarning"] = "Scoop app requires " + string(field) +
                                   ". CX does not execute PowerShell or installers.";
            return row;
        }
    }
    auto urls = strings(m["url"]), hashes = strings(m["hash"]);
    if (urls.size() != 1 || hashes.size() != 1) {
        row["recipeWarning"] = "Scoop requires a single artifact with one pinned hash";
        return row;
    }
    auto url = urls.front(), checksum = hashes.front();
    auto marker = url.find("#/");
    string leaf = marker == string::npos ? "" : url.substr(marker + 2);
    if (marker != string::npos)
        url.resize(marker);
    if (leaf.empty()) {
        auto clean = url.substr(0, url.find('?'));
        leaf = clean.substr(clean.rfind('/') + 1);
    }
    auto suffix = lower(leaf);
    const bool raw = suffix.ends_with(".exe") || suffix.ends_with(".dll");
    if (!raw && !suffix.ends_with(".zip") && !suffix.ends_with(".tar.gz") &&
        !suffix.ends_with(".tgz") && !suffix.ends_with(".tar.xz")) {
        row["recipeWarning"] = "unsupported Scoop payload " + leaf;
        return row;
    }
    auto sep = checksum.find(':');
    string algorithm = "sha256";
    if (sep != string::npos) {
        algorithm = lower(checksum.substr(0, sep));
        checksum.erase(0, sep + 1);
    }
    if (algorithm != "sha256" && algorithm != "sha384" && algorithm != "sha512") {
        row["recipeWarning"] = "Scoop artifact lacks a supported SHA-2 checksum";
        return row;
    }
    string strip = ".";
    if (m.contains("extract_dir")) {
        auto names = strings(m.at("extract_dir"));
        if (raw || names.size() != 1) {
            row["recipeWarning"] = "unsupported Scoop extraction layout";
            return row;
        }
        strip = names.front();
        std::replace(strip.begin(), strip.end(), '\\', '/');
    }
    if (m.contains("extract_to")) {
        row["recipeWarning"] = "Scoop extract_to requires a separate destination layout";
        return row;
    }
    row["recipe"] = payload(url, integrity(algorithm, checksum), leaf, strip, raw,
                            info.at("dependencies"), info);
    return row;
}
} // namespace cx::winfeed
