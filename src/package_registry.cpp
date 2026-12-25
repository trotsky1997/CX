// SPDX-License-Identifier: Apache-2.0
#include "package_registry.hpp"
#include <algorithm>
#include <cctype>
#include <regex>

namespace cx {
namespace {
constexpr size_t max_bytes = 256u * 1024 * 1024;
const std::map<string, string> endpoints = {
    {"homebrew", "https://formulae.brew.sh/api"},
    {"conda-forge", "https://conda.anaconda.org/conda-forge"},
    {"winget", "https://cdn.winget.microsoft.com/cache"},
    {"scoop", "https://raw.githubusercontent.com/ScoopInstaller/Main/master"},
    {"choco", "https://community.chocolatey.org/api/v2"}};

void safe_url(const string &url) {
    auto host = url.substr(std::min(size_t{8}, url.size()), url.find('/', 8) - 8);
    if (!url.starts_with("https://") || host.empty() || host.contains('@') || host.contains('?') ||
        url.contains('#') || url.size() > 4096 ||
        std::ranges::any_of(url, [](unsigned char c) { return c <= 32 || c == 127 || c == '\\'; }))
        fail("registry", "expected a credential-free HTTPS registry URL");
}

void safe_relative(const string &rel) {
    if (rel.empty() || rel.size() > 2048 || rel.starts_with('/') || rel.ends_with('/') ||
        rel.contains("//") || rel.find_first_of("?#:\\%") != string::npos ||
        std::ranges::any_of(rel, [](unsigned char c) { return c < 32 || c == 127; }))
        fail("registry", "invalid registry document name");
    for (const auto &part : path(rel))
        if (part == "." || part == "..")
            fail("registry", "unsafe registry document name");
}

Path cache_key(const Registry &reg, const string &relative) {
    return local(reg.catalog_cache, hash(relative) + ".ref", "registry document reference");
}
string cached(const Registry &reg, const string &relative, size_t limit, bool optional) {
    if (reg.catalog_cache.empty() || !fs::exists(cache_key(reg, relative))) {
        if (optional)
            return {};
        fail("offline", "no cached " + reg.name + " document " + relative +
                            ". Run cx registry manage sync " + reg.name +
                            " or query the package online first.");
    }
    auto ref = cache_key(reg, relative);
    if (!fs::is_regular_file(ref) || fs::is_symlink(ref) || fs::file_size(ref) > 128)
        fail("integrity", "invalid registry document reference");
    auto digest = trim(read(ref));
    if (digest.size() != 64 || digest.find_first_not_of("0123456789abcdef") != string::npos)
        fail("integrity", "invalid registry document digest");
    auto file = local(reg.catalog_cache, digest + ".data", "cached registry document");
    if (!fs::is_regular_file(file) || fs::is_symlink(file) || fs::file_size(file) > limit)
        fail("integrity", "missing or oversized cached document " + relative);
    auto data = read(file);
    if (hash(data) != digest)
        fail("integrity", "damaged registry document " + relative);
    return data;
}
} // namespace

string canonical_registry(const string &value) {
    if (value == "linuxbrew" || value == "brew")
        return "homebrew";
    if (value == "chocolatey")
        return "choco";
    if (value == "conda")
        return "conda-forge";
    return value;
}
bool package_registry(const string &format) { return endpoints.contains(format); }

Registry catalog_registry(const Project *p, const Options &o, const string &name, const Json &spec,
                          const Path &directory) {
    string format = canonical_registry(spec.value("format", name));
    if (format.ends_with("-api"))
        format.resize(format.size() - 4);
    if (!package_registry(format) || spec.contains("user") || spec.contains("channel"))
        fail("registry", "invalid catalog format or scope");
    auto url = spec.value("url", endpoints.at(format));
    safe_url(url);
    if (url.contains('?'))
        fail("registry", "a registry base URL must not contain query parameters");
    while (url.ends_with('/'))
        url.pop_back();
    Registry result{name,
                    format,
                    directory,
                    {{"transport", directory.empty() ? "https" : "snapshot"},
                     {"format", format},
                     {"url", url}}};
    result.offline = o.offline || !directory.empty();
    result.dry = o.dry;
    if (p && directory.empty()) {
        auto root = o.registry_base.empty() ? p->root : o.registry_base;
        result.catalog_cache = local(root, ".cx/registries/catalog-" + hash(format + "|" + url),
                                     "registry metadata cache");
    }
    return result;
}
bool catalog_has(const Registry &reg, const string &rel) {
    safe_relative(rel);
    if (reg.documents)
        return reg.documents->contains(rel);
    if (!reg.directory.empty())
        return fs::is_regular_file(local(reg.directory, rel, "registry document"));
    return !reg.catalog_cache.empty() && fs::exists(cache_key(reg, rel));
}

string catalog_document(const Registry &reg, const string &rel, const string &override_url,
                        size_t limit, const Strings &headers, bool optional) {
    safe_relative(rel);
    if (!limit || limit > max_bytes)
        fail("registry", "invalid registry document size limit");
    auto absent = [&]() -> string {
        if (optional)
            return {};
        fail("missing", "no document " + rel + " in " + reg.name);
    };
    if (reg.documents) {
        auto i = reg.documents->find(rel);
        if (i == reg.documents->end())
            return absent();
        if (i->second.size() > limit)
            fail("catalog", "oversized Git registry document " + rel);
        return i->second;
    }
    if (!reg.directory.empty()) {
        auto file = local(reg.directory, rel, "registry document");
        if (!fs::exists(file))
            return absent();
        if (!fs::is_regular_file(file) || fs::is_symlink(reg.directory / path(rel)) ||
            fs::file_size(file) > limit)
            fail("catalog", "invalid or oversized registry document " + rel);
        return read(file);
    }
    if (reg.offline)
        return cached(reg, rel, limit, optional);
    auto url =
        override_url.empty() ? reg.provenance.at("url").get<string>() + "/" + rel : override_url;
    safe_url(url);
    Temp temp;
    auto body = temp.dir / "response";
    Strings args{"--disable",
                 "--globoff",
                 "--fail",
                 "--silent",
                 "--show-error",
                 "--location",
                 "--max-redirs",
                 "5",
                 "--proto",
                 "=https",
                 "--proto-redir",
                 "=https",
                 "--connect-timeout",
                 "10",
                 "--max-time",
                 "60",
                 "--retry",
                 "2",
                 "--retry-max-time",
                 "70",
                 "--max-filesize",
                 std::to_string(limit),
                 "--compressed",
                 "--output",
                 u8(body),
                 "--write-out",
                 "%{response_code}"};
    for (const auto &header : headers) {
        if (header.empty() || header.size() > 4096 ||
            std::ranges::any_of(header, [](unsigned char c) { return c < 32 || c == 127; }))
            fail("registry", "invalid registry request header");
        args.insert(args.end(), {"--header", header});
    }
    args.insert(args.end(), {"--url", url});
    auto result = run_process(tool("curl"), args, temp.dir);
    if (result.status == 22 && result.out == "404")
        return absent();
    if (result.status || result.out != "200" || !fs::is_regular_file(body) ||
        fs::file_size(body) > limit)
        fail("catalog", "cannot read " + reg.name + "/" + rel + " (HTTP " + result.out + ") " +
                            trim(result.err).substr(0, 500));
    auto data = read(body);
    if (!reg.catalog_cache.empty() && !reg.dry) {
        auto digest = hash(data);
        auto dest = local(reg.catalog_cache, digest + ".data", "registry document");
        if (!fs::is_regular_file(dest) || fs::file_size(dest) != data.size() ||
            file_hash(dest) != digest)
            write(dest, data);
        // Readers can only observe the old or new complete document.
        write(cache_key(reg, rel), digest + "\n");
    }
    return data;
}

bool catalog_member(const string &key) {
    return key.starts_with("Formula/") || key.starts_with("Patches/") ||
           key.starts_with("formula/") || key.starts_with("api/formula/") ||
           key == "formula.json" || key == "api/formula.json" || key == "source.msix" || key.starts_with("manifests/") ||
           key.starts_with("bucket/") || key.ends_with(".nuspec") || key.ends_with(".nupkg") ||
           key.ends_with("repodata.json") || key.ends_with("repodata.json.zst") ||
           key.ends_with(".conda") || key.ends_with(".tar.bz2") ||
           key.starts_with("package/conda-forge/");
}

string catalog_layout(const Path &directory, const GitDocuments *docs) {
    auto exists = [&](const string &name) {
        if (!docs)
            return fs::is_regular_file(directory / path(name));
        return docs->contains(name);
    };
    auto folder = [&](const string &name) {
        if (!docs)
            return fs::is_directory(directory / path(name));
        auto it = docs->lower_bound(name + "/");
        return it != docs->end() && it->first.starts_with(name + "/");
    };
    if (folder("Formula") || folder("formula") || folder("api/formula") || exists("formula.json") ||
        exists("api/formula.json"))
        return "homebrew";
    if (folder("bucket"))
        return "scoop";
    if (exists("source.msix") || folder("manifests"))
        return "winget";
    for (string subdir :
         {"", "linux-64/", "linux-aarch64/", "win-64/", "osx-64/", "osx-arm64/", "noarch/"})
        for (string base : {"repodata.json", "current_repodata.json"})
            if (exists(subdir + base) || exists(subdir + base + ".zst"))
                return "conda-forge";
    if (docs) {
        for (auto &[key, _] : *docs)
            if (key.ends_with(".nuspec"))
                return "choco";
    } else if (!directory.empty() && fs::is_directory(directory))
        for (auto &file : fs::directory_iterator(directory))
            if (!file.is_symlink() && file.is_regular_file() &&
                file.path().extension() == ".nuspec")
                return "choco";
    return {};
}
Json catalog_listing(const Registry &reg, const string &query, const Machine &target) {
    if (reg.format == "homebrew")
        return homebrew_listing(reg, query, target);
    if (reg.format == "conda-forge")
        return conda_listing(reg, query, target);
    return windows_catalog_listing(reg, query, target);
}
Json catalog_detail(const Registry &reg, const string &name, const string &version,
                    const Machine &target, bool installing, const Json &settings) {
    Json row;
    if (reg.format == "homebrew")
        row = homebrew_detail(reg, name, version, target, installing);
    else if (reg.format == "conda-forge")
        row = conda_detail(reg, name, version, target, installing, settings);
    else
        row = windows_catalog_detail(reg, name, version, target, installing);
    if (row.at("name") != name || row.at("registry") != reg.name)
        fail("integrity", "registry returned a different package for " + reg.name + ":" + name);
    if (installing && !row.value("yanked", false) && !row.contains("recipe"))
        fail("recipe", row.value("recipeWarning", "no usable archive for " + name));
    return row;
}
} // namespace cx
