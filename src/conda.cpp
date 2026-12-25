// SPDX-License-Identifier: Apache-2.0
#include "conda.hpp"
#include "catalog_query.hpp"
#include "package_registry.hpp"
#include <archive.h>
#include <algorithm>
#include <array>
#include <charconv>
#include <tuple>

namespace cx {
namespace {
constexpr size_t metadata_limit = 256u * 1024 * 1024;
constexpr size_t package_limit = 48u * 1024 * 1024;
constexpr auto channel = "https://conda.anaconda.org/conda-forge";
constexpr auto api = "https://api.anaconda.org/";
constexpr auto identifier = "abcdefghijklmnopqrstuvwxyzABCDEFGHIJKLMNOPQRSTUVWXYZ0123456789_+.-";
bool token(const string &s, size_t limit = 128) {
    return !s.empty() && s.size() <= limit && s.find_first_not_of(identifier) == string::npos &&
           !s.contains("..") && !s.starts_with('.') && !s.ends_with('.');
}
bool strong_digest(const string &sha) {
    return sha.size() == 64 && sha.find_first_not_of("0123456789abcdef") == string::npos;
}
string text(const Json &row, const string &key) {
    return row.contains(key) && row.at(key).is_string() ? row.at(key).get<string>() : string{};
}
string subdir(const Machine &target) {
    if (target.os == "linux")
        return target.arch == "aarch64" ? "linux-aarch64" : "linux-64";
    if (target.os == "windows" && target.arch == "x86_64")
        return "win-64";
    if (target.os == "macos")
        return target.arch == "aarch64" ? "osx-arm64" : "osx-64";
    fail("platform", "no conda-forge subdirectory for " + target.id);
}
string base_url(const Registry &reg) { return reg.provenance.value("url", channel); }
string uncompress_index(string raw) {
    if (raw.empty())
        return {};
    if (raw.size() < 4 || raw.compare(0, 4, "\x28\xb5\x2f\xfd") != 0)
        return raw;
    std::unique_ptr<archive, decltype(&archive_read_free)> handle(archive_read_new(),
                                                                  archive_read_free);
    auto a = handle.get();
    if (!a || archive_read_support_filter_zstd(a) != ARCHIVE_OK ||
        archive_read_support_format_raw(a) != ARCHIVE_OK ||
        archive_read_open_memory(a, raw.data(), raw.size()) != ARCHIVE_OK)
        fail("catalog", "cannot open zstd-compressed conda repodata");
    archive_entry *entry = nullptr;
    if (archive_read_next_header(a, &entry) != ARCHIVE_OK)
        fail("catalog", "invalid compressed conda repodata");
    string result;
    std::array<char, 65536> buf{};
    for (;;) {
        auto n = archive_read_data(a, buf.data(), buf.size());
        if (!n)
            break;
        if (n < 0 || static_cast<size_t>(n) > metadata_limit - result.size())
            fail("catalog", "corrupt or oversized conda repodata");
        result.append(buf.data(), static_cast<size_t>(n));
    }
    if (archive_read_close(a) != ARCHIVE_OK)
        fail("catalog", "invalid compressed conda repodata");
    return result;
}
string index_bytes(const Registry &reg, const string &platform) {
    auto prefix = platform.empty() ? "" : platform + "/";
    for (string file : {"current_repodata.json.zst", "current_repodata.json", "repodata.json",
                        "repodata.json.zst"}) {
        string rel = prefix + file;
        if (reg.offline && !catalog_has(reg, rel))
            continue;
        auto data = catalog_document(reg, rel, {}, metadata_limit, {}, true);
        if (!data.empty())
            return uncompress_index(std::move(data));
    }
    return {};
}

template <typename Visitor>
void metadata(const Registry &reg, const Machine &target, const string &name, Visitor visit) {
    auto platform = subdir(target);
    bool available = false;
    auto scan = [&](const string &directory, string input) {
        if (input.empty())
            return;
        available = true;
        // Filter by archive filename before constructing package objects. A single
        // conda-forge index can contain more than a hundred thousand builds.
        const char *all =
            "WITH builds AS (SELECT key,value FROM json_each(?1,'$.packages') UNION ALL "
            "SELECT key,value FROM json_each(?1,'$.\"packages.conda\"')) "
            "SELECT key,json_extract(value,'$.name'),json_extract(value,'$.version'),"
            "json_extract(value,'$.subdir'),(SELECT json_extract(?1,'$.info.subdir')) "
            "FROM builds WHERE key NOT IN (SELECT value FROM json_each(?1,'$.removed'))";
        const char *one =
            "WITH builds AS (SELECT key,value FROM json_each(?1,'$.packages') UNION ALL "
            "SELECT key,value FROM json_each(?1,'$.\"packages.conda\"')) "
            "SELECT key,json_extract(value,'$.name'),json_extract(value,'$.version'),"
            "json_extract(value,'$.subdir'),(SELECT json_extract(?1,'$.info.subdir')),value "
            "FROM builds WHERE substr(key,1,length(?2)+1)=?2||'-' "
            "AND key NOT IN (SELECT value FROM json_each(?1,'$.removed'))";
        CatalogQuery rows(std::move(input), name.empty() ? all : one, name);
        while (rows.next()) {
            auto file = rows.text(0, 512);
            auto pkg = rows.text(1, 128);
            if (!name.empty() && name != pkg)
                continue;
            auto version = rows.text(2, 128);
            auto section = rows.text(3, 64), header = rows.text(4, 64);
            if (!header.empty() && !directory.empty() && header != directory)
                fail("integrity", "conda channel subdir differs from its registry path");
            if (section.empty())
                section = header.empty() ? directory : header;
            if ((!directory.empty() && section != directory) ||
                (!header.empty() && header != section))
                fail("integrity", "conda package belongs to a different channel subdir");
            if (section != platform && section != "noarch")
                continue;
            if (!token(pkg) || !token(version)) {
                if (name.empty())
                    continue;
                fail("recipe", "unsupported conda package name or version");
            }
            auto data = name.empty() ? Json{} : Json::parse(rows.text(5), nullptr, false);
            if (!name.empty() && !data.is_object())
                fail("catalog", "malformed conda package metadata");
            visit(pkg, version, file, section, std::move(data));
        }
    };
    for (string dir : {platform, string{"noarch"}})
        scan(dir, index_bytes(reg, dir));
    if (!available && reg.offline)
        scan("", index_bytes(reg, ""));
    if (!available)
        fail(reg.offline && reg.directory.empty() ? "offline" : "missing",
             "no channel index for " + platform + " or noarch. Run cx registry manage sync " + reg.name +
                 " or provide repodata.json.");
}

void api_builds(const Json &doc, const string &name, const string &platform, Json &records) {
    auto owner = doc.value("owner", Json("conda-forge"));
    if (owner.is_object()) {
        auto login = text(owner, "login");
        owner = login;
    }
    if (doc.value("name", "") != name || owner != "conda-forge" || !doc.contains("files") ||
        !doc.at("files").is_array())
        fail("integrity", "unexpected Anaconda package record for " + name);
    for (const auto &file : doc.at("files")) {
        if (file.value("distribution_type", "conda") != "conda" ||
            file.value("owner", "conda-forge") != "conda-forge")
            continue;
        auto labels = file.value("labels", Strings{"main"});
        if (std::ranges::find(labels, string("main")) == labels.end())
            continue;
        const auto &attrs = file.at("attrs");
        auto dir = text(attrs, "subdir");
        if (dir != platform && dir != "noarch")
            continue;
        auto filename = file.at("basename").get<string>();
        if (!filename.starts_with(dir + "/"))
            fail("integrity", "conda artifact subdir differs from declared platform");
        auto row = attrs;
        row["name"] = name;
        row["version"] = file.at("version");
        row["filename"] = filename.substr(dir.size() + 1);
        row["sha256"] = text(file, "sha256");
        if (file.contains("size"))
            row["size"] = file.at("size");
        records.push_back(std::move(row));
    }
}

Json selected_metadata(const Json &candidate) {
    string name = candidate.at("name"), version = candidate.at("version"),
           build = candidate.at("build"), filename = candidate.at("filename"),
           folder = candidate.at("subdir");
    auto base = name + "-" + version + "-" + build;
    if (!token(name) || !token(version) || !token(build) ||
        (filename != base + ".conda" && filename != base + ".tar.bz2") ||
        !candidate.at("build_number").is_number_integer() || candidate.at("build_number") < 0 ||
        candidate.at("build_number") > 999999999)
        fail("integrity", "conda archive name and build metadata disagree for " + name);
    Json result = {{"filename", filename},
                   {"subdir", folder},
                   {"build", build},
                   {"buildNumber", candidate.at("build_number")},
                   {"version", version},
                   {"name", name},
                   {"depends", candidate.value("depends", Strings{})},
                   {"constrains", candidate.value("constrains", Strings{})},
                   {"sha256", text(candidate, "sha256")}};
    if (candidate.contains("size")) {
        if (!candidate.at("size").is_number_integer() || candidate.at("size") <= 0)
            fail("integrity", "invalid conda archive size");
        result["size"] = candidate.at("size");
    }
    return result;
}

Json dependency_edges(const Json &selected) {
    // A CX client compiles headers with its own SDK. A Conda runtime or virtual
    // package describes its producer's environment and cannot replace that SDK.
    static const std::set<string> runtimes = {
        "libgcc",        "libgcc-ng",      "libstdcxx",   "libstdcxx-ng",
        "libcxx",        "libgomp",        "llvm-openmp", "_libgcc_mutex",
        "_openmp_mutex", "ucrt",           "vc",          "vc14_runtime",
        "vc_runtime",    "vs2015_runtime", "vcomp14",     "msys2-conda-epoch"};
    Json edges = Json::array();
    for (string key : {"depends", "constrains"}) {
        for (const auto &spec : selected.at(key).get<Strings>()) {
            auto split = spec.find(' ');
            auto name = spec.substr(0, split);
            auto constraint = split == string::npos ? "" : trim(spec.substr(split + 1));
            if (!token(name) || spec.size() > 512)
                fail("adapter", "unsupported Conda dependency " + spec);
            string role = key == "constrains"       ? "constraint"
                          : name.starts_with("__")  ? "platform"
                          : runtimes.contains(name) ? "runtime"
                                                    : "target";
            edges.push_back({{"name", name},
                             {"role", role},
                             {"matchSpec", spec},
                             {"constraint", constraint},
                             {"active", role == "target"}});
        }
    }
    return edges;
}

Json choose(const Json &records, const string &platform, const string &at, const Json &settings,
            Strings &versions) {
    auto split = at.find('#');
    auto wanted = at.substr(0, split);
    int number = -1;
    if (split != string::npos) {
        auto end = at.data() + at.size();
        auto [finish, ec] = std::from_chars(at.data() + split + 1, end, number);
        if (finish != end || ec != std::errc{} || number < 0)
            fail("version", "expected a numeric Conda build number");
    }
    auto constraint = settings.value("condaMatch", "");
    auto requested = settings.value("condaBuild", "");
    Json selected;
    std::set<string> unique;
    auto rank = [&](const Json &row) {
        return std::tuple{row.at("subdir") == platform, row.at("build_number").get<int>(),
                          row.at("filename").get_ref<const string &>().ends_with(".conda"),
                          row.value("timestamp", 0LL), row.at("build").get<string>()};
    };
    for (const auto &row : records) {
        auto version = text(row, "version"), build = text(row, "build");
        if (!token(version) || !token(build))
            continue;
        unique.insert(version);
        if ((!wanted.empty() && wanted != version) ||
            (number != -1 && row.at("build_number") != number) ||
            (!requested.empty() && requested != build) ||
            !conda_matches(version, build, constraint))
            continue;
        int order = selected.is_null() ? 1 : conda_compare(version, selected.at("version"));
        if (order > 0 || (!order && rank(row) > rank(selected)))
            selected = row;
        else if (row.at("filename") == selected.at("filename") &&
                 row.at("subdir") == selected.at("subdir") &&
                 text(row, "sha256") != text(selected, "sha256"))
            fail("integrity", "conflicting checksums for the same conda archive");
    }
    versions.assign(unique.begin(), unique.end());
    std::sort(versions.begin(), versions.end(), [](const string &x, const string &y) {
        int diff = conda_compare(x, y);
        return diff == 0 ? x < y : diff < 0;
    });
    return selected;
}
string escaped(const string &query) {
    if (query.size() > 200)
        fail("catalog", "conda search term too long");
    constexpr auto digits = "0123456789ABCDEF";
    string result;
    for (unsigned char c : query) {
        if ((c >= 'a' && c <= 'z') || (c >= '0' && c <= '9') || c == '.' || c == '_' || c == '-')
            result += static_cast<char>(c);
        else {
            result += '%';
            result += digits[c >> 4];
            result += digits[c & 15];
        }
    }
    return result;
}
} // namespace

Json conda_listing(const Registry &reg, const string &query, const Machine &target) {
    auto platform = subdir(target);
    Json result = Json::array();
    auto search = "search/" + hash(query) + ".json";
    if (!query.empty() && base_url(reg) == channel && (!reg.offline || catalog_has(reg, search))) {
        auto raw = catalog_document(reg, search, string(api) + "search?name=" + escaped(query),
                                    package_limit);
        auto rows = Json::parse(raw, nullptr, false);
        if (!rows.is_array())
            fail("catalog", "expected a list from Anaconda search");
        for (auto &item : rows) {
            if (item.value("owner", "") != "conda-forge" || !item.value("public", true))
                continue;
            auto versions = item.value("platforms", Json::object());
            Strings platforms;
            if (versions.is_object()) {
                for (const auto &[key, version] : versions.items())
                    platforms.push_back(key);
            } else if (versions.is_array())
                platforms = versions.get<Strings>();
            if (platforms.empty() && item.contains("conda_platforms") &&
                item.at("conda_platforms").is_array())
                platforms = item.at("conda_platforms").get<Strings>();
            auto latest = text(versions, platform);
            auto noarch = text(versions, "noarch");
            if (!noarch.empty() && (latest.empty() || conda_compare(noarch, latest) > 0))
                latest = noarch;
            if (latest.empty())
                latest = text(item, "latest_version");
            if (!platforms.empty() && std::ranges::find(platforms, platform) == platforms.end() &&
                std::ranges::find(platforms, string("noarch")) == platforms.end())
                continue;
            auto name = text(item, "name");
            if (!token(name))
                continue;
            result.push_back({{"name", name},
                              {"latest_version", latest},
                              {"description", text(item, "summary")},
                              {"homepage", text(item, "home")},
                              {"platforms", platforms}});
        }
        return result;
    }
    std::map<string, string> visible;
    metadata(reg, target, "",
             [&](const string &name, const string &version, const string &, const string &, Json) {
                 auto &best = visible[name];
                 if (best.empty() || conda_compare(version, best) > 0)
                     best = version;
             });
    for (auto &[name, version] : visible)
        result.push_back({{"name", name}, {"latest_version", version}});
    return result;
}

Json conda_detail(const Registry &reg, const string &name, const string &at, const Machine &target,
                  bool installing, const Json &settings) {
    auto platform = subdir(target);
    if (!token(name))
        fail("catalog", "invalid Conda package name");
    Json builds = Json::array(), doc = Json::object();
    string article = "package/conda-forge/" + name;
    auto cache = article + ".json";
    bool collection = base_url(reg) == channel && (!reg.offline || catalog_has(reg, cache));
    if (collection) {
        auto bytes = catalog_document(reg, cache, string(api) + article, package_limit);
        doc = Json::parse(bytes, nullptr, false);
        if (!doc.is_object())
            fail("catalog", "expected an Anaconda package document");
        api_builds(doc, name, platform, builds);
    }
    Strings versions;
    auto chosen = choose(builds, platform, at, settings, versions);
    // The owner API omits SHA-256 on some older .tar.bz2 releases. The
    // channel index supplies stronger checksums for retained legacy builds.
    if (!collection || (!chosen.is_null() && !strong_digest(text(chosen, "sha256")))) {
        auto from_index = Json::array();
        try {
            metadata(reg, target, name,
                     [&](const string &, const string &, const string &file, const string &folder,
                         Json row) {
                         row["filename"] = file;
                         row["subdir"] = folder;
                         from_index.push_back(std::move(row));
                     });
        } catch (const internal::Failure &e) {
            if (!collection || (e.code != "offline" && e.code != "missing"))
                throw;
        }
        if (!chosen.is_null()) {
            for (const auto &row : from_index)
                if (row.at("filename") == chosen.at("filename") &&
                    row.at("subdir") == chosen.at("subdir") && strong_digest(text(row, "sha256")))
                    chosen = row;
        } else
            chosen = choose(from_index, platform, at, settings, versions);
    }
    if (chosen.is_null())
        fail("missing",
             "no matching " + platform + " or noarch build for " + reg.name + ":" + name +
                 (at.empty() ? "" : "@" + at) +
                 (settings.contains("condaMatch") ? " " + settings.value("condaMatch", "") : ""));
    auto selected = selected_metadata(chosen);
    auto version = selected.at("version").get<string>();
    auto sha = selected.at("sha256").get<string>();
    auto file = selected.at("filename").get<string>();
    auto rel = selected.at("subdir").get<string>() + "/" + file;
    auto type = file.ends_with(".conda") ? "conda" : "tar.bz2";
    selected["archiveFormat"] = type;
    selected["channel"] = base_url(reg);
    selected["scriptsExecuted"] = false;
    Json row = {{"registry", reg.name},
                {"name", name},
                {"versions", versions},
                {"latest_version", versions.back()},
                {"requested_version", version},
                {"revision",
                 {{"build", selected.at("build")},
                  {"buildNumber", selected.at("buildNumber")},
                  {"subdir", selected.at("subdir")}}},
                {"description", text(doc, "summary")},
                {"homepage", text(doc, "home")},
                {"license", text(chosen, "license")},
                {"conda-forge", selected},
                {"dependenciesResolved", false}};
    if (!strong_digest(sha)) {
        string warning = "no SHA-256 for " + rel + ". Provide a verified channel snapshot.";
        if (installing)
            fail("integrity", warning);
        row["recipeWarning"] = warning;
        return row;
    }
    auto edges = dependency_edges(selected);
    row["recipe"] = {{"urls", Strings{base_url(reg) + "/" + rel}},
                     {"sha256", sha},
                     {"integrity", "sha256:" + sha},
                     {"recipeSha256", hash(selected.dump())},
                     {"archivePath", rel},
                     {"stripPrefix", "."},
                     {"patches", Json::array()},
                     {"dependencies", edges},
                     {"extraction", "conda"},
                     {"payload", "auto"}};
    return row;
}
} // namespace cx
