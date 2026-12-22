// SPDX-License-Identifier: Apache-2.0
#include "windows_catalog.hpp"
#include "conan.hpp"
#include <algorithm>
#include <archive.h>
#include <archive_entry.h>
#include <sqlite3.h>

namespace cx::winfeed {
namespace {
using Archives = std::unique_ptr<archive, decltype(&archive_read_free)>;
using Database = std::unique_ptr<sqlite3, decltype(&sqlite3_close)>;
using Statement = std::unique_ptr<sqlite3_stmt, decltype(&sqlite3_finalize)>;
constexpr size_t MiB = 1024u * 1024;

struct Version {
    string file, digest;
    Strings parts;
};
struct Item {
    string id, title;
    std::map<string, Version> releases;
    Strings versions() const {
        Strings out;
        for (auto &[key, _] : releases)
            out.push_back(key);
        return out;
    }
};
using Index = std::map<string, Item>;

// Consume only Public/index.db from the WinGet v1 catalog. The MSIX is
// never installed and none of its paths are materialized in the project.
string database_bytes(const string &bytes) {
    Archives archive(archive_read_new(), archive_read_free);
    if (!archive || archive_read_support_format_zip(archive.get()) != ARCHIVE_OK ||
        archive_read_open_memory(archive.get(), bytes.data(), bytes.size()) != ARCHIVE_OK)
        fail("catalog", "invalid WinGet source.msix");
    archive_entry *entry = nullptr;
    for (size_t count = 0; count < 8192; ++count) {
        if (archive_read_next_header(archive.get(), &entry) != ARCHIVE_OK)
            break;
        const char *p = archive_entry_pathname(entry);
        if (!p || std::string_view(p) != "Public/index.db")
            continue;
        auto size = archive_entry_size(entry);
        if (archive_entry_filetype(entry) != AE_IFREG || archive_entry_hardlink(entry) ||
            size < 100 || size > 192 * static_cast<int64_t>(MiB))
            fail("catalog", "unexpected WinGet index size or file type");
        string data(static_cast<size_t>(size), '\0');
        for (size_t off = 0; off < data.size();) {
            auto n = archive_read_data(archive.get(), data.data() + off, data.size() - off);
            if (n <= 0)
                fail("catalog", "truncated WinGet index");
            off += size_t(n);
        }
        char extra = 0;
        if (archive_read_data(archive.get(), &extra, 1) != 0 ||
            !data.starts_with("SQLite format 3"))
            fail("catalog", "invalid WinGet index content");
        return data;
    }
    fail("catalog", "missing Public/index.db in WinGet source.msix");
}

struct Catalog {
    // sqlite3_deserialize borrows bytes. Destroy the handle first.
    string bytes;
    Database database{nullptr, sqlite3_close};
    int budget = 100000;
    explicit Catalog(string content) : bytes(std::move(content)) {
        sqlite3 *db = nullptr;
        int status = sqlite3_open_v2(":memory:", &db,
                                     SQLITE_OPEN_READWRITE | SQLITE_OPEN_CREATE |
                                         SQLITE_OPEN_MEMORY | SQLITE_OPEN_NOMUTEX,
                                     nullptr);
        database.reset(db);
        if (status != SQLITE_OK ||
            sqlite3_db_config(db, SQLITE_DBCONFIG_TRUSTED_SCHEMA, 0, nullptr) != SQLITE_OK ||
            sqlite3_db_config(db, SQLITE_DBCONFIG_DEFENSIVE, 1, nullptr) != SQLITE_OK ||
            sqlite3_deserialize(db, "main", reinterpret_cast<unsigned char *>(bytes.data()),
                                bytes.size(), bytes.size(),
                                SQLITE_DESERIALIZE_READONLY) != SQLITE_OK)
            fail("catalog", "cannot read WinGet database");
        sqlite3_limit(db, SQLITE_LIMIT_LENGTH, 1 << 20);
        sqlite3_limit(db, SQLITE_LIMIT_COLUMN, 128);
        sqlite3_limit(db, SQLITE_LIMIT_ATTACHED, 0);
        sqlite3_limit(db, SQLITE_LIMIT_EXPR_DEPTH, 64);
        sqlite3_progress_handler(
            db, 1000, [](void *p) -> int { return --*static_cast<int *>(p) < 0; }, &budget);
        sqlite3_set_authorizer(
            db,
            [](void *, int op, const char *, const char *function, const char *,
               const char *trigger) {
                if (trigger)
                    return SQLITE_DENY;
                if (op == SQLITE_READ || op == SQLITE_SELECT ||
                    (op == SQLITE_FUNCTION && function && std::string_view(function) == "hex"))
                    return SQLITE_OK;
                return SQLITE_DENY;
            },
            nullptr);
    }

    Statement prepare(const char *sql) const {
        sqlite3_stmt *s = nullptr;
        int rc = sqlite3_prepare_v2(database.get(), sql, -1, &s, nullptr);
        Statement stmt(s, sqlite3_finalize);
        if (rc != SQLITE_OK || !s || !sqlite3_stmt_readonly(s))
            fail("catalog", "unsupported WinGet index " + string(sqlite3_errmsg(database.get())));
        return stmt;
    }
    static bool next(const Statement &stmt) {
        auto result = sqlite3_step(stmt.get());
        if (result != SQLITE_DONE && result != SQLITE_ROW)
            fail("catalog", "cannot read rows from the WinGet index");
        return result == SQLITE_ROW;
    }
    static string value(const Statement &stmt, int pos) {
        auto data = sqlite3_column_text(stmt.get(), pos);
        auto n = sqlite3_column_bytes(stmt.get(), pos);
        if (!data || n > 4096)
            fail("catalog", "invalid WinGet column");
        return {reinterpret_cast<const char *>(data), size_t(n)};
    }

    string manifest_path(sqlite3_int64 key) const {
        auto part = prepare("SELECT parent, pathpart FROM pathparts WHERE rowid=?1");
        Strings names;
        while (key && names.size() < 32) {
            sqlite3_reset(part.get());
            sqlite3_bind_int64(part.get(), 1, key);
            if (!next(part))
                fail("catalog", "missing WinGet manifest path");
            auto token = value(part, 1);
            if (token.empty() || token.size() > 220 || token == "." || token == ".." ||
                token.find_first_of("/\\?#:%") != string::npos || token.find('\0') != string::npos)
                fail("catalog", "invalid WinGet manifest path");
            names.push_back(std::move(token));
            key = sqlite3_column_int64(part.get(), 0);
        }
        if (key || names.empty() || names.back() != "manifests")
            fail("catalog", "invalid WinGet path chain");
        std::ranges::reverse(names);
        return join(names, "/");
    }

    Index read(const string &query, bool list) const {
        const char *selection =
            "SELECT i.id,n.name,v.version,m.pathpart,hex(m.hash) FROM manifest m "
            "JOIN ids i ON m.id=i.rowid JOIN names n ON m.name=n.rowid "
            "JOIN versions v ON m.version=v.rowid JOIN channels c ON m.channel=c.rowid "
            "WHERE c.channel='' AND (?1 IS NULL OR i.id=?1 COLLATE NOCASE)";
        auto rows = prepare(selection);
        if (!list)
            sqlite3_bind_text(rows.get(), 1, query.c_str(), int(query.size()), SQLITE_TRANSIENT);
        Index result;
        size_t count = 0;
        while (next(rows)) {
            if (++count > 1000000)
                fail("catalog", "WinGet catalog exceeds the record limit");
            auto id = value(rows, 0), title = value(rows, 1);
            if (list && !contains(id, query) && !contains(title, query))
                continue;
            auto &item = result[lower(id)];
            item.id = id;
            item.title = title;
            auto &v = item.releases[value(rows, 2)];
            if (!list) {
                v.file = manifest_path(sqlite3_column_int64(rows.get(), 3));
                v.digest = lower(value(rows, 4));
                integrity("sha256", v.digest);
            }
        }
        return result;
    }
};

Index tree(const Registry &r, const string &needle, bool list) {
    Index out;
    for (auto &path : paths(r, "manifests/", ".yaml")) {
        auto filename = path.rfind('/');
        if (filename == string::npos)
            continue;
        string key = path.substr(0, filename);
        auto v = key.rfind('/');
        if (v == string::npos || v < 13)
            continue;
        auto package = key.substr(12, v - 12); // manifests/<initial>/
        std::replace(package.begin(), package.end(), '/', '.');
        if (!component(package) ||
            (list ? !contains(package, needle) : lower(package) != lower(needle)))
            continue;
        auto name = lower(path.substr(filename + 1));
        auto folded = lower(package);
        if (name != folded + ".yaml" && name != folded + ".installer.yaml" &&
            !name.starts_with(folded + ".locale."))
            continue;
        auto &item = out[folded];
        item.id = package;
        auto &release = item.releases[key.substr(v + 1)];
        release.parts.push_back(path);
    }
    return out;
}

Json manifest(const Registry &reg, const Version &release, const string &id,
              const string &version) {
    auto read_manifest = [&](const string &file) {
        auto base = text(reg.provenance, "url");
        auto body =
            catalog_document(reg, file, base.empty() ? "" : base + "/" + encode(file, true));
        if (!release.digest.empty() && hash(body) != release.digest)
            fail("integrity", "WinGet manifest checksum mismatch for " + id);
        Json m;
        try {
            m = conan_yaml(body, file);
        } catch (const internal::Failure &e) {
            fail("catalog", "invalid WinGet YAML " + file + " (" + e.what() + ")");
        }
        if (!m.is_object() || lower(text(m, "PackageIdentifier")) != lower(id) ||
            text(m, "PackageVersion") != version)
            fail("integrity", "WinGet manifest does not match the requested release");
        return m;
    };
    if (!release.file.empty())
        return read_manifest(release.file);
    Json result = Json::object();
    // Read the version and installer declarations before the locale file.
    // Other translations cannot replace the default locale or any executable.
    for (const auto &file : release.parts) {
        auto leaf = lower(u8(path(file).filename()));
        if (leaf == lower(id) + ".yaml" || leaf == lower(id) + ".installer.yaml") {
            auto m = read_manifest(file);
            if (result.contains("Installers") && m.contains("Installers"))
                fail("catalog", "multiple WinGet installer declarations");
            result.update(m);
        }
    }
    auto locale = lower(text(result, "DefaultLocale"));
    if (!locale.empty()) {
        auto expected = lower(id) + ".locale." + locale + ".yaml";
        for (auto &file : release.parts) {
            if (lower(u8(path(file).filename())) != expected)
                continue;
            auto m = read_manifest(file);
            for (auto key : {"PackageName", "Publisher", "License", "PackageUrl",
                             "ShortDescription", "Description"})
                if (m.contains(key))
                    result[key] = m.at(key);
        }
    }
    return result;
}

Json dependencies(const Json &installer) {
    Json deps = Json::array();
    const auto it = installer.find("Dependencies");
    if (it != installer.end() && it->is_object()) {
        for (const auto &d : it->value("PackageDependencies", Json::array())) {
            const auto id = text(d, "PackageIdentifier");
            if (!component(id))
                fail("catalog", "invalid WinGet package dependency");
            Json edge = {{"name", id}, {"role", "runtime"}};
            if (d.contains("MinimumVersion"))
                edge["version"] = ">=" + text(d, "MinimumVersion");
            deps.push_back(std::move(edge));
        }
    }
    return deps;
}

bool portable(const string &type, const string &nested) {
    return type == "portable" || (type == "zip" && (nested.empty() || nested == "portable"));
}

Json choose(Json &row, const Json &data, const Machine &target) {
    auto &info = row["winget"];
    info["installers"] = Json::array();
    int score = 0;
    Json best;
    auto arch = target.arch == "aarch64" ? "arm64" : target.arch == "x86_64" ? "x64" : "x86";
    auto candidates = data.value("Installers", Json::array());
    if (!candidates.is_array())
        fail("catalog", "invalid WinGet installers");
    auto defaults = data;
    defaults.erase("Installers");
    for (const auto &item : candidates) {
        if (!item.is_object())
            fail("catalog", "expected WinGet installer metadata");
        Json merged = defaults;
        merged.update(item);
        auto type = lower(text(merged, "InstallerType"));
        auto nested = lower(text(merged, "NestedInstallerType"));
        auto platform = lower(text(merged, "Architecture"));
        info["installers"].push_back({{"architecture", platform},
                                      {"type", type},
                                      {"nestedType", nested},
                                      {"scope", text(merged, "Scope")},
                                      {"portable", portable(type, nested)}});
        int candidate = platform == arch ? 4 : platform == "neutral" ? 2 : 0;
        if (!candidate || !portable(type, nested))
            continue;
        if (text(merged, "Scope") == "user")
            ++candidate;
        if (candidate > score) {
            score = candidate;
            best = std::move(merged);
        }
    }
    if (!score)
        row["recipeWarning"] = "no portable WinGet artifact for " + string(arch) +
                               ". MSI, MSIX and setup programs are never launched.";
    return best;
}
} // namespace

Json winget(const Registry &reg, const string &name, const string &at, const Machine &target,
            bool list) {
    Index records;
    if ((reg.documents || !reg.directory.empty()) && !catalog_has(reg, "source.msix")) {
        records = tree(reg, name, list);
    } else {
        auto bytes = catalog_document(reg, "source.msix", {}, 96 * MiB);
        records = Catalog(database_bytes(bytes)).read(name, list);
    }
    if (list) {
        Json result = Json::array();
        for (const auto &[_, item] : records) {
            auto selected = detail(reg, item.id, "", item.versions(), target);
            result.push_back({{"name", item.id},
                              {"description", item.title},
                              {"latest_version", selected.at("latest_version")}});
        }
        return result;
    }
    auto i = records.find(lower(name));
    if (i == records.end())
        fail("missing", "no WinGet package " + name);
    auto &item = i->second;
    Json row = detail(reg, name, at, item.versions(), target);
    auto version = at.empty() ? text(row, "latest_version") : at;
    const auto &release = item.releases.at(version);
    const auto data = manifest(reg, release, item.id, version);
    auto &info = row["winget"];
    info["id"] = item.id;
    info["name"] = text(data, "PackageName");
    info["publisher"] = text(data, "Publisher");
    if (release.file.empty()) {
        info["files"] = release.parts;
        info["metadataSha256"] = hash(data.dump());
    } else {
        info["manifest"] = release.file;
        info["manifestSha256"] = release.digest;
    }
    row["homepage"] = text(data, "PackageUrl");
    row["description"] = text(data, "ShortDescription");
    row["license"] = text(data, "License");
    auto installer = choose(row, data, target);
    if (!windows(target, row) || installer.is_null())
        return row;
    auto url = text(installer, "InstallerUrl");
    auto sha = integrity("sha256", text(installer, "InstallerSha256"));
    info["selectedArchitecture"] = text(installer, "Architecture");
    info["commands"] = installer.value("Commands", Json::array());
    if (installer.contains("NestedInstallerFiles"))
        info["nestedFiles"] = installer.at("NestedInstallerFiles");
    if (installer.contains("Dependencies"))
        info["dependencies"] = installer.at("Dependencies");
    const bool raw = lower(text(installer, "InstallerType")) == "portable";
    auto filename = name + ".exe";
    if (raw && info["commands"].size() == 1 && info["commands"][0].is_string()) {
        auto command = info["commands"][0].get<string>();
        if (component(command))
            filename = lower(command).ends_with(".exe") ? command : command + ".exe";
    }
    row["recipe"] = payload(url, sha, filename, ".", raw, dependencies(installer), info);
    return row;
}
} // namespace cx::winfeed
