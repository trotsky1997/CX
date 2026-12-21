// SPDX-License-Identifier: Apache-2.0
#include "windows_catalog.hpp"
#include "choco_xml.hpp"
#include "codec.hpp"
#include <algorithm>
#include <set>

namespace cx::winfeed {
namespace {
struct Release {
    string id, version, description, license, homepage, url, algorithm, checksum, nuspec;
    Json deps = Json::array();
    bool latest = false, prerelease = false;
};
using Index = std::map<string, std::map<string, Release>>;

void dependency(Release &entry, string id, const string &range, const string &framework) {
    id = trim(id);
    if (!component(id))
        fail("catalog", "invalid Chocolatey package dependency");
    Json edge = {{"name", id}, {"role", "runtime"}};
    if (!range.empty())
        edge["version"] = range;
    if (!framework.empty())
        edge["framework"] = framework;
    entry.deps.push_back(std::move(edge));
}

void store(Index &index, Release item, const string &name, bool list) {
    if (!component(item.id) || !component(item.version))
        fail("catalog", "invalid Chocolatey package id or version");
    auto key = lower(item.id);
    if (!list && key != lower(name))
        return;
    auto version = item.version;
    if (!index[key].try_emplace(version, std::move(item)).second)
        fail("catalog", "duplicate Chocolatey package " + key + "@" + version);
}

void local_index(const Registry &r, Index &index, const string &name, bool list) {
    for (const auto &file : paths(r, "", ".nuspec")) {
        auto doc = ChocoXml(catalog_document(r, file)).read();
        if (doc.name != "package")
            fail("catalog", "expected nuspec package in " + file);
        auto &meta = doc.child("metadata");
        Release item;
        item.id = meta.value("id");
        item.version = meta.value("version");
        item.nuspec = file;
        item.prerelease = item.version.contains('-');
        item.description = meta.value("description");
        item.license = meta.value("license");
        if (item.license.empty())
            item.license = meta.value("licenseUrl");
        item.homepage = meta.value("projectUrl");
        for (const auto &part : meta.child("dependencies").children) {
            if (part.name == "dependency")
                dependency(item, part.attr("id"), part.attr("version"), "");
            if (part.name == "group")
                for (const auto &dep : part.children)
                    if (dep.name == "dependency")
                        dependency(item, dep.attr("id"), dep.attr("version"),
                                   part.attr("targetFramework"));
        }
        if (!list || contains(item.id, name) || contains(item.description, name))
            store(index, std::move(item), name, list);
    }
}

Release odatapackage(const Element &doc) {
    auto &meta = doc.child("properties");
    Release item;
    item.id = meta.value("Id");
    if (item.id.empty())
        item.id = doc.value("title");
    item.version = meta.value("Version");
    item.description = meta.value("Description");
    if (item.description.empty())
        item.description = doc.value("summary");
    item.license = meta.value("LicenseUrl");
    item.homepage = meta.value("ProjectUrl");
    item.url = doc.child("content").attr("src");
    item.checksum = meta.value("PackageHash");
    item.algorithm = lower(meta.value("PackageHashAlgorithm"));
    item.latest = lower(meta.value("IsLatestVersion")) == "true";
    item.prerelease = lower(meta.value("IsPrerelease")) == "true" || item.version.contains('-');
    auto spec = meta.value("Dependencies");
    for (size_t pos = 0; pos < spec.size();) {
        auto end = spec.find('|', pos);
        auto edge = spec.substr(pos, end - pos);
        if (!edge.empty()) {
            auto i = edge.find(':');
            auto j = i == string::npos ? i : edge.find(':', i + 1);
            dependency(item, edge.substr(0, i),
                       i == string::npos ? "" : edge.substr(i + 1, j - i - 1),
                       j == string::npos ? "" : edge.substr(j + 1));
        }
        if (end == string::npos)
            break;
        pos = end + 1;
    }
    return item;
}

void api_index(const Registry &r, Index &index, const string &name, bool list) {
    auto endpoint = text(r.provenance, "url") + (list ? "/Search" : "/FindPackagesById");
    string term;
    for (auto c : name)
        term += c == '\'' ? "''" : string(1, c);
    auto arg = "%27" + encode(term) + "%27";
    string url =
        endpoint + "()?" +
        (list ? "searchTerm=" + arg + "&targetFramework=%27%27&includePrerelease=false&%24top=40"
              : "id=" + arg);
    std::set<string> seen;
    for (unsigned page = 0; !url.empty(); ++page) {
        if (page >= 32 || !seen.insert(url).second)
            fail("catalog", "excessive or cyclic Chocolatey pagination");
        auto data = catalog_document(r, "odata/" + hash(url) + ".xml", url);
        auto doc = ChocoXml(data).read();
        if (doc.name != "feed")
            fail("catalog", "expected a Chocolatey Atom feed");
        url.clear();
        size_t entries = 0;
        for (const auto &part : doc.children) {
            if (part.name == "link" && part.attr("rel") == "next" && !list) {
                auto href = part.attr("href");
                if (!href.starts_with(endpoint + "?") && !href.starts_with(endpoint + "()?"))
                    fail("catalog", "unexpected Chocolatey pagination endpoint");
                url = href;
            }
            if (part.name == "entry") {
                ++entries;
                store(index, odatapackage(part), name, list);
            }
        }
        // The community feed emits a next link even on a short final page.
        if (entries < 40 && url.contains("$skiptoken=") &&
            endpoint == "https://community.chocolatey.org/api/v2/FindPackagesById")
            break;
        if (!entries)
            break;
    }
}

Json summary(const Registry &r, const string &name, const std::map<string, Release> &releases,
             const string &at, const Machine &target) {
    Strings versions;
    string stable;
    for (auto &[version, record] : releases) {
        versions.push_back(version);
        if (record.latest && !record.prerelease)
            stable = version;
    }
    auto row = detail(r, name, at, std::move(versions), target);
    if (stable.empty())
        for (auto &entry : row.at("versions")) {
            auto v = entry.get<string>();
            if (!releases.at(v).prerelease) {
                stable = v;
                break;
            }
        }
    if (!stable.empty())
        row["latest_version"] = stable;
    return row;
}

// Only a content-addressed package is imported. Chocolatey intentionally
// puts imperative setup in PowerShell; those scripts are never interpreted.
void archive(const Registry &r, Json &row, const Release &item) {
    string url = item.url, digest, local_file;
    if (!item.nuspec.empty()) {
        auto prefix = item.nuspec.substr(0, item.nuspec.rfind('/') + 1);
        auto filename = item.id + "." + item.version + ".nupkg";
        for (auto &file : Strings{prefix + filename, prefix + lower(filename),
                                  item.nuspec.substr(0, item.nuspec.size() - 7) + ".nupkg",
                                  "archives/" + filename, "archives/" + lower(filename)}) {
            if (catalog_has(r, file)) {
                local_file = file;
                break;
            }
        }
        if (local_file.empty()) {
            row["recipeWarning"] = "the Chocolatey mirror lacks a matching .nupkg";
            return;
        }
        digest = integrity("sha256", hash(catalog_document(r, local_file, {}, 256u * 1024 * 1024)));
        url = "https://community.chocolatey.org/api/v2/package/" + encode(item.id) + "/" +
              encode(item.version);
    } else {
        if (item.checksum.empty() || item.url.empty() ||
            (item.algorithm != "sha512" && item.algorithm != "sha384" &&
             item.algorithm != "sha256")) {
            row["recipeWarning"] = "Chocolatey requires a package URL and SHA-2 hash";
            return;
        }
        auto decoded = unbase64(item.checksum, 64);
        if (!decoded)
            fail("integrity", "invalid Chocolatey package checksum encoding");
        digest = integrity(item.algorithm, hex_bytes(*decoded));
    }
    auto &info = row.at("choco");
    info["packageIntegrity"] = digest;
    if (!local_file.empty())
        info["archive"] = local_file;
    row["recipe"] = payload(url, digest, "", ".", false, item.deps, info);
    if (!local_file.empty())
        row["recipe"]["archivePath"] = local_file;
}
} // namespace

Json chocolatey(const Registry &r, const string &name, const string &at, const Machine &target,
                bool list) {
    Index entries;
    if (r.documents || !r.directory.empty())
        local_index(r, entries, name, list);
    else
        api_index(r, entries, name, list);
    if (list) {
        auto results = Json::array();
        for (const auto &[key, releases] : entries) {
            auto selected = text(summary(r, key, releases, "", target), "latest_version");
            auto &value = releases.at(selected);
            results.push_back({{"name", value.id},
                               {"latest_version", value.version},
                               {"description", value.description},
                               {"license", value.license}});
        }
        return results;
    }
    auto &releases = entries[lower(name)];
    auto row = summary(r, name, releases, at, target);
    auto &record = releases.at(at.empty() ? text(row, "latest_version") : at);
    row["description"] = record.description;
    row["homepage"] = record.homepage;
    row["license"] = record.license;
    auto &info = row["choco"];
    info["id"] = record.id;
    info["version"] = record.version;
    info["dependencies"] = record.deps;
    info["format"] = "nupkg";
    info["mode"] = "embedded-files-only";
    if (!record.nuspec.empty())
        info["nuspec"] = record.nuspec;
    if (windows(target, row))
        archive(r, row, record);
    return row;
}
namespace {
// The archive must agree with the catalog identity, even when a caller
// supplies it through --archive. Only the outer request chooses the CPU.
void verify_identity(const Path &root, const Json &record) {
    bool found = false;
    for (const auto &file : fs::directory_iterator(root)) {
        if (!file.is_regular_file() || lower(u8(file.path().extension())) != ".nuspec")
            continue;
        if (found || file.file_size() > 8u * 1024 * 1024)
            fail("catalog", "expected one small .nuspec at the package root");
        auto doc = ChocoXml(read(file.path())).read();
        auto &meta = doc.child("metadata");
        if (doc.name != "package" || lower(meta.value("id")) != lower(text(record, "name")) ||
            meta.value("version") != text(record, "version"))
            fail("integrity", "Chocolatey package identity differs from the requested release");
        found = true;
    }
    if (!found)
        fail("catalog", "missing root .nuspec in Chocolatey package");
}

int architecture_score(string filename, const string &arch) {
    filename = lower(filename);
    for (const auto *token : {"x86_64", "x86-64", "amd64", "x64", "64bit", "win64"})
        if (filename.contains(token))
            return arch == "x86_64" ? 2 : 0;
    for (const auto *token : {"aarch64", "arm64"})
        if (filename.contains(token))
            return arch == "aarch64" ? 2 : 0;
    for (const auto *token : {"i386", "i686", "x86", "32bit", "win32", "arm32"})
        if (filename.contains(token))
            return 0;
    return 1;
}

bool embedded_payload(const Path &root) {
    for (const auto &file : fs::recursive_directory_iterator(root)) {
        if (!file.is_regular_file())
            continue;
        auto suffix = lower(u8(file.path().extension()));
        for (auto *type : {".exe", ".dll", ".lib", ".a", ".h", ".hpp", ".hh", ".hxx", ".wasm"})
            if (suffix == type)
                return true;
    }
    return false;
}
} // namespace

Path unpack_chocolatey(const Path &extracted, const Path &scratch, Json &record) {
    verify_identity(extracted, record);
    auto &meta = record.at("choco");
    auto arch = machine(text(meta, "target")).arch;
    // Embedded binaries and headers are already usable as inert files.
    // Do not interpret .ps1 or follow a URL from inside the package.
    if (embedded_payload(extracted))
        return extracted;
    int best = 0;
    std::vector<Path> matches;
    for (const auto &file : fs::recursive_directory_iterator(extracted)) {
        if (!file.is_regular_file() || lower(u8(file.path().extension())) != ".zip")
            continue;
        auto rel = file.path().lexically_relative(extracted);
        if (lower(u8(*rel.begin())) != "tools")
            continue;
        int score = architecture_score(u8(rel), arch);
        if (score > best) {
            matches.clear();
            best = score;
        }
        if (score && score == best)
            matches.push_back(file.path());
    }
    if (matches.size() != 1)
        fail("recipe",
             matches.empty()
                 ? "no compatible embedded Chocolatey payload. CX never runs PowerShell installers"
                 : "ambiguous Chocolatey payload. A single architecture-specific ZIP is required");
    auto &zip = matches.front();
    auto choice = u8(zip.lexically_relative(extracted));
    std::replace(choice.begin(), choice.end(), '\\', '/');
    Json selected = {{"path", choice}, {"sha256", file_hash(zip)}, {"arch", arch}};
    if (meta.contains("embedded") && meta.at("embedded") != selected)
        fail("integrity", "embedded Chocolatey archive differs from lock");
    meta["embedded"] = std::move(selected);
    auto inner = scratch / "embedded";
    extract_archive(zip, inner);
    if (!embedded_payload(inner))
        fail("recipe", "no embedded program, public headers or library in Chocolatey ZIP");
    auto first = fs::directory_iterator(inner);
    if (first->is_directory()) {
        auto single = first->path();
        if (++first == fs::directory_iterator())
            return single;
    }
    return inner;
}
} // namespace cx::winfeed
