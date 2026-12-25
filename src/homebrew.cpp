// SPDX-License-Identifier: Apache-2.0
#include "homebrew.hpp"
#include "package_registry.hpp"
#include "catalog_query.hpp"
#include <algorithm>
#include <regex>

namespace cx {
namespace {
constexpr size_t bulk_limit = 96u * 1024 * 1024;
constexpr size_t detail_limit = 3u * 1024 * 1024;

bool sha256(const string &digest) {
    return digest.size() == 64 && digest.find_first_not_of("0123456789abcdef") == string::npos;
}
bool https(const string &url) {
    return url.size() > 8 && url.size() < 4096 && url.starts_with("https://") && url[8] != '/' &&
           !url.substr(8, url.find('/', 8) - 8).contains('@') &&
           !std::ranges::any_of(
               url, [](unsigned char c) { return c <= 32 || c == 127 || c == '\\'; });
}
bool formula_name(const string &name) {
    static const std::regex valid(
        "^[A-Za-z0-9_+][A-Za-z0-9_.+-]{0,127}(@[0-9][A-Za-z0-9_.-]{0,31})?$");
    return std::regex_match(name, valid) && !name.ends_with('.') && !name.contains("..");
}
string optional_string(const Json &item, const string &key) {
    return item.contains(key) && item.at(key).is_string() ? item.at(key).get<string>() : string{};
}
string brew_version(const string &version, int revision) {
    if (revision < 0 || revision > 999999999)
        fail("catalog", "invalid formula revision");
    return revision ? version + "#" + std::to_string(revision) : version;
}
string platform(const Machine &target) {
    if (target.os == "linux")
        return target.arch == "aarch64" ? "arm64_linux" : "x86_64_linux";
    return {};
}
string bulk_path(const Registry &reg) {
    if (catalog_has(reg, "api/formula.json"))
        return "api/formula.json";
    if (!reg.offline || catalog_has(reg, "formula.json"))
        return "formula.json";
    return {};
}
Json aggregate_formula(const Registry &reg, const string &bulk, const string &name) {
    CatalogQuery rows(catalog_document(reg, bulk, {}, bulk_limit),
                      "SELECT value FROM json_each(?1) WHERE json_extract(value,'$.name')=?2",
                      name);
    if (!rows.next())
        fail("missing", "no formula " + name + " in " + reg.name);
    auto row = Json::parse(rows.text(0, detail_limit), nullptr, false);
    if (!row.is_object() || rows.next())
        fail("catalog", "invalid or duplicate formula " + name);
    return row;
}
Json formula(const Registry &reg, const string &name, const Machine &target) {
    if (!formula_name(name))
        fail("catalog", "invalid formula name " + name);
    string relative = "formula/" + name + ".json";
    if (reg.offline && catalog_has(reg, "api/" + relative))
        relative = "api/" + relative;
    if (reg.offline && !catalog_has(reg, relative)) {
        if (auto bulk = bulk_path(reg); !bulk.empty())
            return aggregate_formula(reg, bulk, name);
        for (const auto &file :
             {"Formula/" + name.substr(0, 1) + "/" + name + ".rb", "Formula/" + name + ".rb"})
            if (catalog_has(reg, file))
                return tap_formula(reg, file, name, target);
    }
    auto source = catalog_document(reg, relative, {}, detail_limit);
    auto result = Json::parse(source, nullptr, false);
    if (!result.is_object())
        fail("catalog", "expected a Homebrew formula object in " + relative);
    return result;
}

Json dependencies(const Json &row, const Machine &target) {
    auto no_link = row.value("no_linkage_dependencies", Strings{});
    std::set<std::pair<string, string>> seen;
    Json edges = Json::array();
    auto add = [&](const string &name, string role, const string &field, bool active) {
        if (!formula_name(name))
            fail("recipe", "unsupported Homebrew dependency " + name);
        if (role == "target" && std::ranges::find(no_link, name) != no_link.end())
            role = "runtime";
        if (seen.emplace(name, role).second)
            edges.push_back({{"name", name}, {"role", role}, {"kind", field}, {"active", active}});
    };
    for (string field : {"dependencies", "recommended_dependencies", "build_dependencies",
                         "test_dependencies", "optional_dependencies"}) {
        string role = field == "build_dependencies"      ? "build"
                      : field == "test_dependencies"     ? "test"
                      : field == "optional_dependencies" ? "optional"
                                                         : "target";
        for (auto &dep : row.value(field, Strings{}))
            add(dep, role, field, role != "optional");
    }
    for (const auto &dep : row.value("uses_from_macos", Json::array())) {
        bool active = target.os != "macos";
        if (dep.is_string())
            add(dep.get<string>(), "target", "uses_from_macos", active);
        else if (dep.is_object() && dep.size() == 1) {
            auto it = dep.begin();
            auto tags = it->is_array() ? it->get<Strings>() : Strings{it->get<string>()};
            for (const auto &tag : tags)
                add(it.key(),
                    tag == "build"  ? "build"
                    : tag == "test" ? "test"
                                    : "target",
                    "uses_from_macos", active);
        } else
            fail("recipe", "unsupported uses_from_macos declaration");
    }
    return edges;
}
Json patches(const Registry &reg, const Json &row) {
    Json result = Json::array();
    const auto checksums = row.value("local_patch_checksums", Json::object());
    for (auto &item : row.value("patches", Json::array())) {
        string strip = item.value("strip", "p1");
        if (strip.size() != 2 || strip[0] != 'p' || strip[1] < '0' || strip[1] > '9')
            fail("recipe", "invalid Homebrew patch prefix");
        Json patch = {{"strip", strip[1] - '0'}};
        string digest;
        if (item.contains("file")) {
            string file = item.at("file");
            if (!file.starts_with("Patches/") || file.contains("..") ||
                file.find_first_not_of(
                    "ABCDEFGHIJKLMNOPQRSTUVWXYZabcdefghijklmnopqrstuvwxyz0123456789.@_+-/") !=
                    string::npos)
                fail("recipe", "unsafe Homebrew patch path");
            digest = checksums.value(file, "");
            if (!reg.directory.empty())
                patch["file"] = file;
            else {
                string commit = row.value("tap_git_head", "");
                if (row.value("tap", "") != "homebrew/core" || commit.size() != 40 ||
                    commit.find_first_not_of("0123456789abcdef") != string::npos)
                    fail("recipe", "local Homebrew patch needs a pinned tap snapshot");
                patch["url"] = "https://raw.githubusercontent.com/Homebrew/homebrew-core/" +
                               commit + "/" + file;
            }
        } else {
            string url = item.value("url", "");
            if (!https(url))
                fail("recipe", "a Homebrew patch requires an HTTPS URL");
            patch["url"] = url;
            digest = item.value("sha256", "");
        }
        if (!sha256(digest))
            fail("recipe", "a Homebrew patch requires SHA-256");
        patch["integrity"] = "sha256:" + digest;
        result.push_back(std::move(patch));
    }
    return result;
}

Json bottle_info(const Json &formula, const string &variant, const Machine &target) {
    auto stable = formula.value("bottle", Json::object()).value("stable", Json::object());
    auto files = stable.value("files", Json::object());
    if (!files.is_object())
        fail("catalog", "invalid Homebrew bottle table");
    auto tag = files.contains(variant) && !variant.empty() ? variant
               : files.contains("all")                     ? "all"
                                                           : "";
    Json result = {{"rebuild", stable.value("rebuild", 0)},
                   {"selected", nullptr},
                   {"available", Json::array()}};
    for (auto &[key, item] : files.items())
        result["available"].push_back(key);
    if (stable.contains("manifest_sha256"))
        result["manifestSha256"] = stable.at("manifest_sha256");
    if (tag.empty())
        return result;
    auto &file = files.at(tag);
    auto digest = file.value("sha256", ""), url = file.value("url", "");
    if (!sha256(digest) || !https(url) ||
        (url.contains("/blobs/sha256:") && !url.ends_with("/blobs/sha256:" + digest)))
        fail("integrity", "invalid Homebrew bottle checksum or URL");
    string cellar = file.value("cellar", "");
    result["selected"] = {
        {"tag", tag},
        {"url", url},
        {"sha256", digest},
        {"cellar", cellar},
        {"headerImport", (target.os == "linux" || tag == "all") &&
                             cellar == ":any_skip_relocation" &&
                             optional_string(formula, "pour_bottle_only_if").empty()}};
    return result;
}

string requirement_problem(const Json &row, const Machine &target) {
    for (const auto &item : row.value("requirements", Json::array())) {
        auto specs = item.value("specs", Strings{});
        if (!specs.empty() && std::ranges::find(specs, string("stable")) == specs.end())
            continue;
        auto kind = item.value("name", ""), version = optional_string(item, "version");
        if ((kind == "macos" || kind == "linux") && kind != target.os)
            return "formula requires " + kind;
        if (kind == "arch") {
            if (version == "arm64")
                version = "aarch64";
            if (target.arch != version)
                return "formula requires " + version;
        }
    }
    return {};
}

Json source_recipe(const Registry &reg, const Json &doc, const Json &edges, const string &variant) {
    auto stable = doc.value("urls", Json::object()).value("stable", Json::object());
    auto digest = optional_string(stable, "checksum"), url = optional_string(stable, "url");
    if (!sha256(digest) || !https(url) || url.ends_with(".git") ||
        !optional_string(stable, "using").empty() || !optional_string(stable, "tag").empty())
        fail("recipe", "Homebrew stable source needs an HTTPS archive and SHA-256");
    Strings urls{url};
    for (auto &mirror : stable.value("mirrors", Strings{})) {
        if (!https(mirror))
            fail("recipe", "invalid Homebrew mirror URL");
        urls.push_back(mirror);
    }
    auto patch = patches(reg, doc);
    Json recipe = {{"urls", urls},     {"integrity", "sha256:" + digest},
                   {"sha256", digest}, {"stripPrefix", "auto"},
                   {"patches", patch}, {"dependencies", edges}};
    // API analytics and unrelated tap commits must not invalidate this recipe.
    Json relevant = {{"source", recipe}, {"variant", variant}};
    for (auto key : {"name", "versions", "revision", "version_scheme", "ruby_source_checksum",
                     "disabled", "requirements"})
        if (doc.contains(key))
            relevant[key] = doc.at(key);
    recipe["recipeSha256"] = hash(relevant.dump());
    return recipe;
}

void list_snapshot(const Registry &reg, Json &result) {
    std::set<string> names;
    auto consider = [&](const string &file) {
        if (((file.starts_with("formula/") || file.starts_with("api/formula/")) &&
             file.ends_with(".json")) ||
            (file.starts_with("Formula/") && file.ends_with(".rb"))) {
            auto name = u8(path(file).stem());
            if (formula_name(name) && names.insert(name).second)
                result.push_back({{"name", name}});
        }
    };
    if (reg.documents) {
        for (auto &[file, _] : *reg.documents)
            consider(file);
    } else if (!reg.directory.empty()) {
        for (string dir : {"formula", "Formula", "api/formula"}) {
            auto base = local(reg.directory, dir, "Homebrew snapshot");
            if (!fs::is_directory(base))
                continue;
            for (auto &entry : fs::directory_iterator(base)) {
                if (entry.is_symlink())
                    continue;
                if (entry.is_regular_file())
                    consider(dir + "/" + u8(entry.path().filename()));
                else if (dir == "Formula" && entry.is_directory())
                    for (auto &item : fs::directory_iterator(entry.path()))
                        if (!item.is_symlink() && item.is_regular_file())
                            consider(u8(item.path().lexically_relative(reg.directory)));
            }
        }
    }
    if (result.empty())
        fail(reg.directory.empty() ? "offline" : "missing",
             "no Homebrew snapshot. Run cx registry manage sync " + reg.name +
                 " or provide formula.json or a Formula directory.");
}
} // namespace

Json homebrew_listing(const Registry &reg, const string &, const Machine &) {
    Json result = Json::array();
    auto bulk = bulk_path(reg);
    if (bulk.empty()) {
        list_snapshot(reg, result);
        return result;
    }
    CatalogQuery rows(
        catalog_document(reg, bulk, {}, bulk_limit),
        "SELECT json_extract(value,'$.name'), json_extract(value,'$.versions.stable'),"
        "json_extract(value,'$.revision'), json_extract(value,'$.desc'),"
        "json_extract(value,'$.license'), json_extract(value,'$.disabled'),"
        "json_extract(value,'$.aliases') FROM json_each(?1)");
    std::set<string> seen;
    while (rows.next()) {
        auto name = rows.text(0, 161), version = rows.text(1, 128);
        if (!formula_name(name) || !seen.insert(name).second)
            fail("catalog", "invalid or duplicate Homebrew formula name");
        Json row = {{"name", name},
                    {"latest_version", brew_version(version, rows.number(2))},
                    {"description", rows.text(3)},
                    {"license", rows.text(4)},
                    {"revision", rows.number(2)},
                    {"yanked", rows.number(5) != 0}};
        auto aliases = rows.text(6);
        if (!aliases.empty() && aliases != "[]")
            row["homebrew"]["aliases"] = Json::parse(aliases);
        result.push_back(std::move(row));
    }
    if (result.empty())
        fail("catalog", "empty Homebrew formula index");
    return result;
}

Json homebrew_detail(const Registry &reg, const string &name, const string &at,
                     const Machine &target, bool installing) {
    auto doc = formula(reg, name, target);
    if (doc.value("name", "") != name)
        fail("integrity", "Homebrew returned a different formula for " + name);
    string tag = platform(target);
    auto variants = doc.value("variations", Json::object());
    if (!tag.empty() && variants.contains(tag)) {
        const auto &variant = variants.at(tag);
        if (!variant.is_object() || variant.contains("name") || variant.contains("tap"))
            fail("catalog", "invalid identity in Homebrew platform variation");
        doc.update(variant);
    }
    auto version = optional_string(doc.value("versions", Json::object()), "stable");
    int revision = doc.value("revision", 0);
    if (version.empty())
        fail("recipe", "no stable Homebrew version for " + name);
    auto selected = brew_version(version, revision);
    if (!at.empty() && at != "stable" && at != version && at != selected &&
        !(revision == 0 && at == version + "#0"))
        fail("missing", reg.name + ":" + name + " provides " + selected + ", requested " + at);
    bool disabled = doc.value("disabled", false);
    auto problem = requirement_problem(doc, target);
    Json brew = {{"formula", name},
                 {"stable", version},
                 {"revision", revision},
                 {"versionScheme", doc.value("version_scheme", 0)},
                 {"target", target.id},
                 {"variation", variants.contains(tag) ? tag : "default"},
                 {"recipeExecuted", false},
                 {"disabled", disabled},
                 {"deprecated", doc.value("deprecated", false)},
                 {"bottle", bottle_info(doc, tag, target)}};
    for (auto key : {"tap", "tap_git_head", "ruby_source_path", "ruby_source_checksum", "aliases",
                     "oldnames", "versioned_formulae", "requirements", "uses_from_macos_bounds",
                     "keg_only", "disable_reason", "deprecation_reason"})
        if (doc.contains(key))
            brew[key] = doc.at(key);
    Json row = {{"registry", reg.name},
                {"name", name},
                {"versions", Strings{selected}},
                {"latest_version", selected},
                {"revision", revision},
                {"homebrew", brew},
                {"description", optional_string(doc, "desc")},
                {"homepage", optional_string(doc, "homepage")},
                {"license", optional_string(doc, "license")},
                {"yanked", disabled},
                {"dependenciesResolved", false}};
    if (!at.empty())
        row["requested_version"] = selected;
    if (disabled) {
        row["yanked_versions"][selected] = optional_string(doc, "disable_reason");
        if (installing)
            fail("yanked", "disabled Homebrew formula " + name);
    }
    if (!problem.empty()) {
        if (installing)
            fail("platform", name + ": " + problem);
        row["metadataWarning"] = problem;
    }
    try {
        auto edges = dependencies(doc, target);
        row["recipe"] = source_recipe(reg, doc, edges, tag);
    } catch (const internal::Failure &e) {
        if (installing)
            throw;
        row["recipeWarning"] = e.what();
    }
    return row;
}

void select_bottle(Json &record, const Json &adapter) {
    if (!adapter.contains("bottle"))
        return;
    if (record.at("provider") != "homebrew" || adapter.at("bottle") != "headers")
        fail("adapter", "bottle = \"headers\" requires a Homebrew formula");
    auto &brew = record.at("homebrew");
    auto &bottle = brew.at("bottle").at("selected");
    if (!bottle.is_object() || !bottle.at("headerImport").get<bool>())
        fail("platform", "no relocatable Homebrew bottle for " + brew.at("target").get<string>());
    auto digest = bottle.at("sha256").get<string>();
    auto revision = brew.at("revision").get<int>();
    string folder = record.at("name").get<string>() + "/" + brew.at("stable").get<string>() +
                    (revision ? "_" + std::to_string(revision) : "");
    Json source = {{"payload", "headers"},
                   {"urls", Json::array({bottle.at("url")})},
                   {"integrity", "sha256:" + digest},
                   {"sha256", digest},
                   {"recipeSha256", record.at("source").at("recipeSha256")},
                   {"stripPrefix", folder},
                   {"patches", Json::array()},
                   {"bottle", true}};
    brew["source"] = record.at("source");
    record["source"] = std::move(source);
}
void download_bottle(const string &url, const Path &to) {
    // GHCR permits anonymous pull tokens for public Homebrew bottles. Scope it
    // to this repository and keep it out of arguments, logs and the lock.
    const string prefix = "https://ghcr.io/v2/homebrew/core/";
    auto end = url.find("/blobs/sha256:", prefix.size());
    if (!url.starts_with(prefix) || end == string::npos || end > prefix.size() + 160)
        fail("registry", "unsupported Homebrew bottle URL");
    auto repo = url.substr(prefix.size(), end - prefix.size());
    if (repo.empty() || repo.starts_with('/') || repo.contains("//") || repo.contains("..") ||
        repo.find_first_not_of(
            "abcdefghijklmnopqrstuvwxyzABCDEFGHIJKLMNOPQRSTUVWXYZ0123456789._-/") != string::npos ||
        !sha256(url.substr(end + 14)))
        fail("registry", "invalid Homebrew bottle repository or digest");
    string auth =
        "https://ghcr.io/token?service=ghcr.io&scope=repository:homebrew/core/" + repo + ":pull";
    auto response = catalog_document(Registry{"homebrew", "homebrew", {}}, "token", auth, 65536);
    auto document = Json::parse(response, nullptr, false);
    string token = optional_string(document, "token");
    if (token.empty() || token.size() > 32768 ||
        std::ranges::any_of(token, [](unsigned char c) { return c <= 32 || c >= 127; }))
        fail("registry", "no anonymous pull token for Homebrew bottle");
    Temp temp;
    auto header = temp.dir / "header";
    write(header, "Authorization: Bearer " + token + "\n");
    auto r = run_process(tool("curl"),
                         {"--disable",         "--globoff",  "--fail",        "--silent",
                          "--show-error",      "--location", "--max-redirs",  "5",
                          "--proto",           "=https",     "--proto-redir", "=https",
                          "--connect-timeout", "10",         "--max-time",    "180",
                          "--max-filesize",    "536870912",  "--header",      "@" + u8(header),
                          "--output",          u8(to),       "--url",         url},
                         temp.dir);
    if (r.status || !fs::is_regular_file(to))
        fail("source", "cannot download public Homebrew bottle for " + repo);
}
} // namespace cx
