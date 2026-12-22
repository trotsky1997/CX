#include "conan.hpp"

#include <algorithm>
#include <cctype>
#include <regex>

namespace cx {
namespace {
constexpr size_t max_json = 16 * 1024 * 1024;
bool valid_part(const string &p) {
    return !p.empty() && p.size() <= 128 && p.front() != '.' && !p.ends_with('.') &&
           !p.contains("..") &&
           p.find_first_not_of(
               "ABCDEFGHIJKLMNOPQRSTUVWXYZabcdefghijklmnopqrstuvwxyz0123456789._+-") ==
               string::npos;
}
void require_part(const string &p) {
    if (!valid_part(p))
        fail("conan", "invalid Conan reference component");
}
bool remote(const Registry &r) { return r.provenance.contains("url"); }
string scope(const Registry &r) {
    return r.provenance.at("user").get<string>() + "/" + r.provenance.at("channel").get<string>();
}
string escape_search(const string &s) {
    string out;
    constexpr char digits[] = "0123456789ABCDEF";
    for (unsigned char c : s) {
        if ((c >= 'a' && c <= 'z') || (c >= 'A' && c <= 'Z') || (c >= '0' && c <= '9') ||
            c == '-' || c == '_' || c == '.')
            out += char(c);
        else {
            out += '%';
            out += digits[c >> 4];
            out += digits[c & 15];
        }
    }
    return out;
}
string get(const Registry &r, const string &rel, const string &query = "", bool empty = false) {
    if (rel.empty() || !rel.starts_with("v2/conans/") || rel.contains("..") || rel.contains("//") ||
        rel.find_first_not_of(
            "ABCDEFGHIJKLMNOPQRSTUVWXYZabcdefghijklmnopqrstuvwxyz0123456789._+-/") != string::npos)
        fail("conan", "invalid Conan v2 document");
    if (!r.directory.empty()) {
        string key =
            (rel == "v2/conans/search" || rel.ends_with("/files") || rel.ends_with("/latest"))
                ? rel + ".json"
                : rel;
        return registry_text(r, key);
    }
    Temp tmp;
    auto file = tmp.dir / "download";
    auto url = r.provenance.at("url").get<string>() + "/" + rel;
    if (!query.empty())
        url += "?q=" + query;
    auto result = run_process(tool("curl"),
                              {"--disable",
                               "--proto",
                               "=https",
                               "--proto-redir",
                               "=https",
                               "--location",
                               "--max-redirs",
                               "4",
                               "--silent",
                               "--show-error",
                               "--connect-timeout",
                               "10",
                               "--max-time",
                               "40",
                               "--retry",
                               "2",
                               "--retry-max-time",
                               "45",
                               "--max-filesize",
                               std::to_string(max_json),
                               "--output",
                               u8(file),
                               "--write-out",
                               "%{response_code}",
                               "--url",
                               url},
                              tmp.dir);
    auto code = trim(result.out);
    if (code == "404")
        fail("missing", "Conan document not found: " + rel);
    if (result.status || code != "200" || !fs::is_regular_file(file) ||
        fs::file_size(file) > max_json)
        fail("conan", "Conan v2 request failed for " + rel + " (HTTP " + code + ", curl " +
                          std::to_string(result.status) + ")");
    if (!empty && fs::file_size(file) == 0)
        fail("conan", "empty document for " + rel);
    return read(file);
}
Json object(const Registry &r, const string &rel, const string &query = "") {
    Json doc = Json::parse(get(r, rel, query), nullptr, false);
    if (!doc.is_object())
        fail("conan", "expected a JSON object for " + rel);
    return doc;
}
using Versions = std::map<string, Strings>;
Versions references(const Registry &r, const string &name, bool exact) {
    auto query = escape_search(name);
    if (!exact)
        query = query.empty() ? "*" : "*" + query + "*";
    auto doc = object(r, "v2/conans/search", query);
    if (!doc.contains("results") || !doc.at("results").is_array())
        fail("conan", "Conan search response lacks results");
    Versions found;
    for (const auto &item : doc.at("results")) {
        if (!item.is_string())
            fail("conan", "malformed search reference");
        string ref = item.get<string>();
        auto slash = ref.find('/'), at = ref.find('@');
        if (slash == string::npos || slash >= at)
            continue;
        auto id = ref.substr(0, slash), v = ref.substr(slash + 1, at - slash - 1);
        auto channel = at == string::npos ? "_/_" : ref.substr(at + 1);
        if (channel != scope(r) || !valid_part(id) || !valid_part(v) || (exact && id != name))
            continue;
        found[id].push_back(v);
    }
    for (auto &[_, v] : found) {
        std::sort(v.begin(), v.end(), conan_newer);
        v.erase(std::unique(v.begin(), v.end()), v.end());
    }
    return found;
}
Json folders(const Registry &r, const string &name) {
    auto file = "recipes/" + name + "/config.yml";
    auto y = conan_yaml(registry_text(r, file), file);
    auto versions = y.value("versions", Json::object());
    if (!versions.is_object() || versions.empty())
        fail("conan", "missing version map in " + file);
    Json result = Json::object();
    for (const auto &[version, spec] : versions.items()) {
        if (!valid_part(version))
            continue;
        string dir = spec.is_object() ? spec.value("folder", "") : "";
        require_part(dir);
        result[version] = dir;
    }
    return result;
}
string export_file(const Path &dir, const string &name) {
    auto p = local(dir, name, "Conan export");
    if (!fs::is_regular_file(p) || fs::is_symlink(p) || fs::file_size(p) > max_json)
        fail("conan", "missing or oversized Conan export " + name);
    return read(p);
}
void unpack_export(const string &contents, const Path &dest) {
    Temp archive;
    write(archive.dir / "export.tgz", contents);
    extract_archive(archive.dir / "export.tgz", dest);
}
string root_path(const Registry &r, const string &name, const string &version) {
    require_part(name);
    require_part(version);
    return "v2/conans/" + name + "/" + version + "/" + scope(r) + "/";
}
bool valid_revision(const string &v) {
    return (v.size() == 32 || v.size() == 40 || v.size() == 64) &&
           v.find_first_not_of("0123456789abcdefABCDEF") == string::npos;
}
struct Metadata {
    string python, data, folder;
    Json original = Json::object();
};
Metadata metadata(const Registry &r, const string &name, const string &version, const string &rev,
                  const Json &dirs) {
    Metadata m;
    if (!remote(r)) {
        if (!rev.empty())
            fail("conan", "recipe revision needs a Conan v2 registry. Pin a Git index with --ref");
        m.folder = "recipes/" + name + "/" + dirs.at(version).get<string>() + "/";
        m.python = registry_text(r, m.folder + "conanfile.py");
        m.data = registry_text(r, m.folder + "conandata.yml");
        m.original["folder"] = m.folder;
        return m;
    }
    auto root = root_path(r, name, version);
    auto info = rev.empty() ? object(r, root + "latest") : Json{{"revision", rev}};
    auto revision = info.value("revision", "");
    if (!valid_revision(revision))
        fail("conan", "invalid recipe revision");
    auto endpoint = root + "revisions/" + revision + "/files";
    auto doc = object(r, endpoint);
    if (!doc.contains("files") || !doc.at("files").is_object() ||
        !doc.at("files").contains("conanfile.py"))
        fail("conan", "exported Conan recipe does not contain conanfile.py");
    const auto &files = doc.at("files");
    m.original["revision"] = revision;
    if (info.contains("time"))
        m.original["revisionTime"] = info.at("time");
    m.original["hasExportSources"] = files.contains("conan_sources.tgz");
    m.original["filesSha256"] = hash(files.dump());
    m.original["user"] = r.provenance.at("user");
    m.original["channel"] = r.provenance.at("channel");
    m.python = get(r, endpoint + "/conanfile.py");
    if (files.contains("conandata.yml"))
        m.data = get(r, endpoint + "/conandata.yml");
    else if (files.contains("conan_export.tgz")) {
        auto ar = get(r, endpoint + "/conan_export.tgz");
        m.original["exportSha256"] = hash(ar);
        Temp dir;
        unpack_export(ar, dir.dir / "export");
        m.data = export_file(dir.dir / "export", "conandata.yml");
    } else
        fail("conan", "recipe " + name + " has no exported conandata.yml");
    return m;
}
} // namespace

Registry conan_registry(const string &name, const Json &spec, const Options &o,
                        const Path &mirror) {
    auto url = spec.value("url", "https://center2.conan.io");
    while (url.ends_with('/'))
        url.pop_back();
    auto user = spec.value("user", "_"), channel = spec.value("channel", "_");
    require_part(user);
    require_part(channel);
    if ((user == "_") != (channel == "_"))
        fail("conan", "specify both Conan user and channel");
    static const std::regex valid(
        R"(^https://[a-zA-Z0-9][a-zA-Z0-9.-]*(:[0-9]{1,5})?(/[a-zA-Z0-9_~+.-]+)*$)");
    if (url.size() > 2048 || !std::regex_match(url, valid) || url.contains("..") ||
        url.ends_with("/."))
        fail("conan", "expected a credential-free HTTPS Conan v2 endpoint");
    if (o.offline && mirror.empty())
        fail("offline",
             "use --index-dir with a Conan mirror or restore a cached locked dependency");
    return {name,
            "conan",
            mirror,
            {{"format", "conan"},
             {"transport", mirror.empty() ? "conan-v2" : "snapshot"},
             {"url", url},
             {"user", user},
             {"channel", channel}}};
}

void check_conan_remote(const Registry &r) {
    // Use a bounded search, not a full registry enumeration.
    (void)references(r, "cx-registry-read-probe", true);
}
Json conan_listing(const Registry &r, const string &query) {
    Json rows = Json::array();
    if (remote(r)) {
        for (const auto &[name, items] : references(r, query, false))
            rows.push_back(
                {{"name", name}, {"latest_version", items.front()}, {"versions", items}});
        return rows;
    }
    auto add = [&](const string &name) {
        if (valid_part(name))
            rows.push_back({{"name", name}});
    };
    if (r.documents) {
        for (const auto &[f, _] : *r.documents)
            if (f.starts_with("recipes/") && f.ends_with("/config.yml") &&
                std::ranges::count(f, '/') == 2)
                add(f.substr(8, f.find('/', 8) - 8));
    } else {
        auto root = local(r.directory, "recipes", "Conan recipes");
        if (!fs::is_directory(root))
            fail("conan", "expected recipes/<package>/config.yml");
        for (const auto &dir : fs::directory_iterator(root))
            if (!dir.is_symlink() && dir.is_directory() &&
                fs::is_regular_file(dir.path() / "config.yml"))
                add(u8(dir.path().filename()));
    }
    return rows;
}
Json conan_package(const Registry &r, const string &id, const string &at, bool installing) {
    require_part(id);
    auto mark = at.find('#');
    auto requested = at.substr(0, mark);
    if (!requested.empty() && !conan_range(requested))
        require_part(requested);
    string revision;
    if (mark != string::npos) {
        revision = at.substr(mark + 1);
        if (!valid_revision(revision) || requested.empty())
            fail("conan", "expected version#recipe-revision");
    }
    Strings versions;
    Json dirs;
    if (remote(r)) {
        auto results = references(r, id, true);
        if (results.contains(id))
            versions = results.at(id);
    } else {
        dirs = folders(r, id);
        for (auto &[v, _] : dirs.items())
            versions.push_back(v);
        std::sort(versions.begin(), versions.end(), conan_newer);
    }
    if (conan_range(requested))
        requested = conan_select(versions, requested);
    if (versions.empty() ||
        (!requested.empty() && std::ranges::find(versions, requested) == versions.end()))
        fail("missing", "no Conan release for " + id + (requested.empty() ? "" : "@" + at));
    auto v = requested.empty() ? versions.front() : requested;
    Json row = {{"registry", r.name},
                {"name", id},
                {"version", v},
                {"versions", versions},
                {"latest_version", versions.front()},
                {"dependenciesResolved", false}};
    if (!at.empty())
        row["requested_version"] = v;
    try {
        auto input = metadata(r, id, v, revision, dirs);
        auto data = conan_yaml(input.data, "conandata.yml");
        auto facts = conan_python(input.python, id, v, data);
        auto &identity = input.original;
        auto ref = id + "/" + v;
        if (remote(r) && scope(r) != "_/_")
            ref += "@" + scope(r);
        if (identity.contains("revision")) {
            row["revision"] = identity.at("revision");
            ref += "#" + row.at("revision").get<string>();
        }
        identity["reference"] = ref;
        identity["conanfileSha256"] = hash(input.python);
        identity["conandataSha256"] = hash(input.data);
        identity["recipeExecuted"] = false;
        for (auto k : {"license", "description", "homepage", "packageType", "settings",
                       "optionNames", "optionDefaults", "booleanOptions"})
            if (facts.contains(k))
                row[k] = facts[k];
        row["conan"] = identity;
        // The /latest endpoint adds the publication time. Looking up the same
        // immutable revision directly must produce the same recipe identity.
        identity.erase("revisionTime");
        auto recipe = Json{{"urls", Json::array()},
                           {"patches", Json::array()},
                           {"stripPrefix", "auto"},
                           {"recipeSha256", hash(identity.dump())},
                           {"dependencies", facts.at("dependencies")}};
        if (facts.contains("unresolved"))
            recipe["unresolvedRequirements"] = facts.at("unresolved");
        conan_sources(recipe, data, v, input.folder, remote(r));
        if (remote(r) && !recipe.at("patches").empty()) {
            if (!identity.at("hasExportSources").get<bool>())
                fail("recipe", "missing conan_sources.tgz for declared Conan patches");
            recipe["conanExport"] = {
                {"name", id}, {"version", v}, {"revision", row.at("revision")}};
        }
        row["recipe"] = recipe;
    } catch (const internal::Failure &e) {
        if (installing || e.code == "integrity" || e.code == "registry" || e.code == "conan" ||
            e.code == "missing")
            throw;
        row["recipeWarning"] = e.what();
    }
    return row;
}

void conan_patches(const Registry &r, const Json &source, const Path &dest) {
    const auto &key = source.at("conanExport");
    auto revision = key.at("revision").get<string>();
    if (!valid_revision(revision) || !remote(r))
        fail("conan", "invalid Conan export identity");
    string base =
        root_path(r, key.at("name"), key.at("version")) + "revisions/" + revision + "/files/";
    auto raw = get(r, base + "conan_sources.tgz");
    unpack_export(raw, dest);
}
} // namespace cx
