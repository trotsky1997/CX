#include "upstream.hpp"
#include <iostream>
#include "package_registry.hpp"
#include "conan.hpp"
#include "catalog_registry.hpp"
#include "catalog_search_bridge.hpp"
#include "catalog_offline_coordinate_query.hpp"
#include <algorithm>
#include <regex>
#include <tuple>

namespace cx {
namespace {
constexpr std::size_t max_bytes = 8 * 1024 * 1024;
string clean(string text) {
    for (char &c : text)
        if (static_cast<unsigned char>(c) < 32 || c == 127)
            c = ' ';
    return text;
}
string fold(string s) {
    for (auto &c : s)
        if (c >= 'A' && c <= 'Z')
            c = static_cast<char>(c - 'A' + 'a');
    return s;
}
string field(const Json &row, const string &name) {
    if (!row.contains(name) || !row.at(name).is_string())
        return {};
    return clean(row.at(name).get<string>());
}
string description(const Json &row) {
    if (!row.contains("description") || !row.at("description").is_array())
        return field(row, "description");
    Strings text;
    for (const auto &line : row.at("description"))
        if (line.is_string())
            text.push_back(clean(line.get<string>()));
    return join(text, " ");
}
void copy_fields(Json &out, const Json &in, const Strings &names) {
    for (const auto &key : names)
        if (in.contains(key))
            out[key] = in.at(key);
}
void check_name(const string &value) {
    static const std::regex valid(R"(^[a-zA-Z0-9_+][a-zA-Z0-9_.+-]{0,127}$)");
    if (!std::regex_match(value, valid) || value.ends_with('.'))
        fail("catalog", "invalid package name or version: " + clean(value));
}

struct Source : Registry {
    explicit Source(const Registry &r) : Registry(r) {}
    Source(const string &n, const Path &d) : Registry{n, n, d} {}
    bool has_document(const string &relative) const {
        return documents ? documents->contains(relative) : fs::exists(directory / path(relative));
    }
    string read_text(const string &relative) const {
        if (documents) {
            auto it = documents->find(relative);
            if (it == documents->end())
                fail("missing", "no Git registry document: " + relative);
            if (it->second.size() > max_bytes)
                fail("catalog", "oversized Git registry document: " + relative);
            return it->second;
        }
        auto &offline = directory;
        string data;
        if (!offline.empty()) {
            auto f = local(offline, relative, "index path");
            if (!fs::is_regular_file(f))
                fail("missing", "missing local document: " + u8(f));
            if (fs::file_size(f) > max_bytes)
                fail("catalog", "oversized local document: " + u8(f));
            data = read(f);
        } else {
            string url;
            if (format == "xmake")
                url = (relative.ends_with(".json")
                           ? "https://packages.xmake.io/data/"
                           : "https://raw.githubusercontent.com/xmake-io/xmake-repo/master/") +
                      relative;
            else if (format == "vcpkg")
                url = "https://raw.githubusercontent.com/microsoft/vcpkg/master/" + relative;
            else if (format == "bcr")
                url = relative == "modules.json" ? "https://api.github.com/repos/bazelbuild/"
                                                   "bazel-central-registry/git/trees/main:modules"
                                                 : "https://bcr.bazel.build/" + relative;
            else
                fail("catalog", "unknown source: " + name);
            Temp tmp;
            // Keep response bodies out of stdout. On a retry curl can truncate the
            // partial file, but cannot retract any data already written to a pipe.
            auto body = tmp.dir / "response";
            auto r = run_process(tool("curl"),
                                 {"--disable",
                                  "--fail",
                                  "--silent",
                                  "--show-error",
                                  "--proto",
                                  "=https",
                                  "--connect-timeout",
                                  "8",
                                  "--max-time",
                                  "25",
                                  "--retry",
                                  "2",
                                  "--retry-max-time",
                                  "35",
                                  "--max-filesize",
                                  std::to_string(max_bytes),
                                  "--output",
                                  u8(body),
                                  "--write-out",
                                  "%{response_code}",
                                  "--url",
                                  url},
                                 tmp.dir);
            if (r.status == 22 && r.out == "404")
                fail("missing", "no document at " + url);
            if (r.status || r.out != "200" || !fs::is_regular_file(body) ||
                fs::file_size(body) > max_bytes)
                fail("catalog", "cannot read " + url + " " + clean(trim(r.err)));
            data = read(body);
        }
        return data;
    }
    Json read_json(const string &relative) const {
        auto data = read_text(relative);
        auto doc = Json::parse(data, nullptr, false);
        if (!doc.is_object())
            fail("catalog", "expected a JSON object in " + relative);
        return doc;
    }
};

string port_version(const Json &port) {
    for (const auto &field_name :
         {"version", "version-string", "version-date", "version-semver", "baseline"}) {
        auto version = field(port, field_name);
        if (version.empty())
            continue;
        auto revision = port.value("port-version", 0);
        return revision ? version + "#" + std::to_string(revision) : version;
    }
    fail("catalog", "missing vcpkg version field");
}

Json catalog_source_detail(const Source &s, const string &name, const string &at, bool installing = false) {
    if (s.format == "conan")
        return conan_package(s, name, at, installing);
    Json row = {{"registry", s.name}, {"name", name}, {"dependenciesResolved", false}};
    Strings versions;
    if (s.format == "cx") {
        auto rel = git_release(s.directory, name, at);
        versions.push_back(rel.at("version"));
        row["release"] = rel;
        row["latest_version"] = rel.at("version");
    } else if (s.format == "xmake") {
        Json doc;
        if (!s.directory.empty() && !s.has_document("packages/" + name + ".json"))
            doc = xmake_manifest(s, name);
        else
            doc = s.read_json("packages/" + name + ".json");
        if (field(doc, "name") != name)
            fail("catalog", "Xmake returned a different package");
        versions = doc.at("versions").get<Strings>();
        copy_fields(row, doc,
                    {"description", "homepage", "license", "latest_version", "platforms", "configs",
                     "urls", "kind", "latest_tag", "deps", "repository_url", "updated_at"});
    } else if (s.format == "vcpkg") {
        auto port = s.read_json("ports/" + name + "/vcpkg.json");
        if (field(port, "name") != name)
            fail("catalog", "vcpkg returned a different port");
        auto releases = s.read_json("versions/" + name.substr(0, 1) + "-/" + name + ".json");
        row["latest_version"] = port_version(port);
        row["description"] = description(port);
        copy_fields(
            row, port,
            {"homepage", "license", "supports", "dependencies", "features", "default-features"});
        row["revisions"] = releases.at("versions");
        for (const auto &v : row.at("revisions")) {
            auto value = port_version(v);
            versions.push_back(value);
            if (value == at)
                row["revision"] = v;
        }
    } else if (s.format == "bcr") {
        auto doc = s.read_json("modules/" + name + "/metadata.json");
        versions = doc.at("versions").get<Strings>();
        copy_fields(row, doc, {"homepage", "maintainers", "repository", "yanked_versions"});
        auto yanked = doc.value("yanked_versions", Json::object());
        for (const auto &v : versions)
            if (!yanked.contains(v))
                row["latest_version"] = v;
        if (!at.empty() && std::find(versions.begin(), versions.end(), at) != versions.end()) {
            row["source"] = s.read_json("modules/" + name + "/" + at + "/source.json");
            row["yanked"] = yanked.contains(at);
        }
    } else {
        auto index = native_index(s.directory);
        const auto &entries = index.at("packages");
        if (!entries.contains(name))
            fail("missing", "no native record for " + name);
        const auto &entry = entries.at(name);
        row["owner"] = entry.at("owner");
        if (index.contains("bindings"))
            for (auto &[key, record] : index.at("bindings").items())
                if (record.at("package") == name)
                    row["bindings"][key] = record;
        for (const auto &version : entry.at("versions")) {
            versions.push_back(version.at("version"));
            if (!version.value("yanked", false))
                row["latest_version"] = version.at("version");
        }
        auto selected = at.empty() ? field(row, "latest_version") : at;
        const auto records=catalog_offline_native_coordinates(s.name,{{"format","cx-index/1"},{"packages",{{name,entry}}}});
        const auto matches=catalog_offline_coordinate_query(records,{name,s.name,selected,{},{}});
        row["coordinate_records"]=Json::array();
        for(const auto& record:matches.matches) {
            row["coordinate_records"].push_back({{"registry",record.registry},{"name",record.name},{"version",record.version},
                {"platform",record.platform},{"variant",record.variant}});
            row["release"]=record.raw;
        }
        row["coordinate_status"]=matches.status==OfflineCoordinateStatus::found?"found":matches.status==OfflineCoordinateStatus::ambiguous?"ambiguous":"missing";
    }
    if (s.format == "vcpkg" && at.ends_with("#0"))
        return catalog_source_detail(s, name, at.substr(0, at.size() - 2));
    if (!at.empty() && std::ranges::find(versions, at) == versions.end()) {
        if (s.format == "xmake" && std::ranges::find(versions, "v" + at) != versions.end())
            return catalog_source_detail(s, name, "v" + at);
        if (s.format == "vcpkg" && !at.contains('#'))
            for (auto &ver : versions)
                if (ver.starts_with(at + "#"))
                    return catalog_source_detail(s, name, ver);
    }
    if (!at.empty()) {
        if (std::find(versions.begin(), versions.end(), at) == versions.end())
            fail("missing", s.name + ":" + name + " does not list " + at);
        row["requested_version"] = at;
    }
    row["versions"] = versions;
    return row;
}

Json listing(const Source &s, const string &query) {
    if (s.format == "catalog")
        return catalog_registry_listing(s, query);
    if (s.format == "conan")
        return conan_listing(s, query);
    Json out = Json::array();
    if (s.format == "cx") {
        auto rel = git_release(s.directory);
        out.push_back({{"name", rel.at("name")},
                       {"latest_version", rel.at("version")},
                       {"exports", rel.at("exports")}});
    } else if (s.format == "cx-index") {
        auto doc = native_index(s.directory);
        for (const auto &[key, p] : doc.at("packages").items()) {
            Json item = {{"name", key}, {"owner", p.at("owner")}};
            for (const auto &v : p.at("versions"))
                if (!v.value("yanked", false)) {
                    item["latest_version"] = v.at("version");
                    item.erase("exports");
                    if (v.contains("exports"))
                        item["exports"] = v.at("exports");
                }
            out.push_back(item);
        }
    } else if (s.format == "vcpkg") {
        auto doc = s.read_json("versions/baseline.json");
        if (!doc.at("default").is_object())
            fail("catalog", "invalid vcpkg baseline");
        for (const auto &[key, v] : doc.at("default").items())
            out.push_back({{"name", key}, {"latest_version", port_version(v)}});
    } else if (s.format == "bcr") {
        if (s.documents && !s.has_document("modules.json")) {
            for (auto &[file, _] : *s.documents) {
                if (!file.starts_with("modules/") || !file.ends_with("/metadata.json") ||
                    std::ranges::count(file, '/') != 2)
                    continue;
                out.push_back({{"name", u8(path(file).parent_path().filename())}});
            }
        } else if (!s.directory.empty() && !s.has_document("modules.json")) {
            auto root = local(s.directory, "modules", "BCR modules");
            if (!fs::is_directory(root))
                fail("catalog", "no BCR modules directory in " + u8(s.directory));
            for (const auto &f : fs::directory_iterator(root))
                if (!fs::is_symlink(f.path()) && f.is_directory() &&
                    fs::is_regular_file(f.path() / "metadata.json"))
                    out.push_back({{"name", u8(f.path().filename())}});
        } else {
            auto doc = s.read_json("modules.json");
            if (doc.at("truncated").get<bool>() || !doc.at("tree").is_array())
                fail("catalog", "incomplete BCR modules listing");
            for (const auto &entry : doc.at("tree"))
                if (entry.at("type") == "tree")
                    out.push_back({{"name", entry.at("path")}});
        }
    } else {
        if (s.documents && !s.has_document("index.json")) {
            for (auto &[file, _] : *s.documents) {
                if (!file.starts_with("packages/") || !file.ends_with("/xmake.lua") ||
                    std::ranges::count(file, '/') != 3)
                    continue;
                out.push_back({{"name", u8(path(file).parent_path().filename())}});
            }
            return out;
        }
        if (!s.directory.empty() && !s.has_document("index.json")) {
            auto packages = local(s.directory, "packages", "Xmake packages");
            if (!fs::is_directory(packages))
                fail("registry", "no Xmake packages directory");
            for (auto &letter : fs::directory_iterator(packages)) {
                if (fs::is_symlink(letter.path()) || !letter.is_directory())
                    continue;
                for (auto &dir : fs::directory_iterator(letter.path()))
                    if (!fs::is_symlink(dir.path()) && dir.is_directory() &&
                        fs::is_regular_file(dir.path() / "xmake.lua"))
                        out.push_back({{"name", u8(dir.path().filename())}});
            }
            return out;
        }
        auto doc = s.read_json("index.json");
        if (!doc.at("packages").is_array())
            fail("catalog", "invalid Xmake index");
        for (const auto &pkg : doc.at("packages")) {
            Json item = Json::object();
            copy_fields(item, pkg,
                        {"name", "latest_version", "description", "license", "platforms"});
            out.push_back(item);
        }
    }
    return out;
}

void print_info(const Json &view) {
    std::cout << field(view, "registry") << ":" << field(view, "name") << "  "
         << field(view, "latest_version") << "  " << field(view, "license") << "\n";
    for (auto key : {"description", "homepage", "owner", "requested_version"})
        if (auto value = field(view, key); !value.empty())
            std::cout << "  " << key << "  " << value << "\n";
    auto versions = view.at("versions").get<Strings>();
    std::cout << "  versions (" << versions.size() << ")  " << clean(join(versions, ", ")) << "\n";
    Strings platforms, options;
    if (view.contains("platforms") && view.at("platforms").is_object())
        for (const auto &[key, _] : view.at("platforms").items())
            platforms.push_back(clean(key));
    if (view.contains("configs") && view.at("configs").is_array())
        for (const auto &cfg : view.at("configs"))
            if (auto key = field(cfg, "name"); !key.empty())
                options.push_back(key);
    if (!platforms.empty())
        std::cout << "  platforms  " << join(platforms, ", ") << "\n";
    if (!options.empty())
        std::cout << "  options  " << join(options, ", ") << "\n";
    for (auto key : {"revision", "source", "yanked", "yanked_versions", "release", "bindings"})
        if (view.contains(key) && !view.at(key).empty())
            std::cout << "  " << key << "  " << view.at(key).dump() << "\n";
}
} // namespace

string registry_text(const Registry &reg, const string &relative) {
    if (relative.empty() || relative.starts_with('/') || relative.contains("..") ||
        relative.contains('\\') || relative.contains(':') || relative.contains('?') ||
        relative.contains('#') || relative.contains('%') || relative.contains(' '))
        fail("registry", "invalid index document path");
    if (reg.format == "vcpkg" && reg.directory.empty() && relative.starts_with("git-trees/")) {
        auto slash = relative.find('/', 10);
        auto tree = relative.substr(10, slash - 10);
        auto oid = [](const string &id) {
            return id.size() == 40 && id.find_first_not_of("abcdef0123456789") == string::npos;
        };
        if (!oid(tree) || slash == string::npos)
            fail("registry", "invalid port tree identifier");
        auto filename = relative.substr(slash + 1);
        auto api = [](const string &resource, bool raw) {
            Temp tmp;
            auto body = tmp.dir / "response";
            auto result =
                run_process(tool("curl"),
                            {"--disable",
                             "--fail",
                             "--silent",
                             "--show-error",
                             "--proto",
                             "=https",
                             "--connect-timeout",
                             "8",
                             "--max-time",
                             "30",
                             "--retry",
                             "2",
                             "--retry-max-time",
                             "35",
                             "--max-filesize",
                             std::to_string(max_bytes),
                             "--output",
                             u8(body),
                             "--write-out",
                             "%{response_code}",
                             "--header",
                             raw ? "Accept: application/vnd.github.raw+json"
                                 : "Accept: application/vnd.github+json",
                             "--url",
                             "https://api.github.com/repos/microsoft/vcpkg/git/" + resource},
                            tmp.dir);
            if (result.status || result.out != "200" || !fs::is_regular_file(body) ||
                fs::file_size(body) > max_bytes)
                fail("registry", "cannot fetch historical vcpkg tree: " + trim(result.err));
            return read(body);
        };
        static thread_local std::map<string, Json> trees;
        if (!trees.contains(tree)) {
            auto doc = Json::parse(api("trees/" + tree + "?recursive=1", false), nullptr, false);
            if (!doc.is_object() || doc.value("sha", "") != tree || doc.value("truncated", true) ||
                !doc.contains("tree"))
                fail("registry", "incomplete vcpkg Git tree");
            if (trees.size() >= 32)
                trees.clear();
            trees[tree] = doc.at("tree");
        }
        for (auto &item : trees.at(tree)) {
            if (item.at("path") != filename || item.at("type") != "blob" ||
                item.at("mode") != "100644")
                continue;
            string sha = item.at("sha");
            if (!oid(sha) || item.value("size", 0u) > max_bytes)
                fail("registry", "invalid Git blob");
            auto bytes = api("blobs/" + sha, true);
            if (bytes.size() != item.value("size", 0u))
                fail("integrity", "incomplete historical port metadata");
            return bytes;
        }
        fail("missing", "no file " + filename + " in vcpkg tree " + tree);
    }
    return Source(reg).read_text(relative);
}
Json upstream_package(const Registry &reg, const string &name, const string &at, bool installing,
                      const Machine &target, const Json &settings) {
    if (reg.format == "catalog") {
        auto row = catalog_registry_detail(reg, name, at, settings);
        if (installing) {
            internal::Failure error("catalog_material_required",
                "catalog metadata must be resolved through an explicitly declared material adapter or native-index");
            error.evidence = row.at("package");
            throw error;
        }
        return row;
    }
    if (reg.format == "homebrew" && name.contains('@'))
        (void)coordinate(reg.name + ":" + name + "@stable");
    else
        check_name(name);
    if (conan_range(at) && reg.format != "conan")
        fail("version", "bracket ranges require a Conan registry");
    auto row = package_registry(reg.format)
                   ? catalog_detail(reg, name, at, target, installing, settings)
                   : catalog_source_detail(Source(reg), name, at, installing);
    auto v = row.value("requested_version", row.value("latest_version", ""));
    if (reg.format == "xmake" && row.contains("versions") &&
        std::ranges::find(row.at("versions"), Json("v" + v)) != row.at("versions").end())
        v = "v" + v;
    if (reg.format == "vcpkg" && !at.empty() && !at.contains('#')) {
        int newest = -1;
        for (auto &rev : row.at("revisions")) {
            auto value = port_version(rev);
            auto n = rev.value("port-version", 0);
            if (value.substr(0, value.find('#')) == at && n > newest) {
                v = value;
                row["revision"] = rev;
                newest = n;
            }
        }
    }
    if (!v.empty()) {
        if (reg.format == "bcr" && !row.contains("source")) {
            try {
                row["source"] = Source(reg).read_json("modules/" + name + "/" + v + "/source.json");
            } catch (const internal::Failure &e) {
                if (installing)
                    throw;
                row["metadataWarning"] = e.what();
            }
        }
        row["version"] = v;
        if (reg.format == "vcpkg" && !row.contains("revision"))
            for (auto &r : row.at("revisions"))
                if (port_version(r) == v)
                    row["revision"] = r;
        if (reg.format == "vcpkg" && row.at("latest_version") != v && row.contains("revision")) {
            auto tree = row.at("revision").value("git-tree", "");
            if (tree.size() == 40 && tree.find_first_not_of("0123456789abcdef") == string::npos) {
                auto dir = "git-trees/" + tree + "/";
                try {
                    auto port = Json::parse(registry_text(reg, dir + "vcpkg.json"), nullptr, false);
                    if (!port.is_object() || port.value("name", "") != name ||
                        port_version(port) != v)
                        fail("integrity",
                             "historical port metadata disagrees for " + name + "@" + v);
                    for (auto k : {"description", "homepage", "license", "supports", "dependencies",
                                   "features", "default-features"})
                        row.erase(k);
                    row["portDirectory"] = dir;
                    row["description"] = description(port);
                    copy_fields(row, port,
                                {"homepage", "license", "supports", "dependencies", "features",
                                 "default-features"});
                } catch (const internal::Failure &e) {
                    if (installing)
                        throw;
                    row["metadataWarning"] = e.what();
                }
            }
        }
        if (installing && (row.value("yanked", false) ||
                           row.value("release", Json::object()).value("yanked", false)))
            fail("yanked", "withdrawn package: " + name + "@" + v);
        if (reg.format != "cx-index" && reg.format != "cx" && reg.format != "conan" &&
            !package_registry(reg.format)) {
            try {
                row["recipe"] = translate_recipe(reg, row, v, installing);
            } catch (const internal::Failure &err) {
                if (installing)
                    throw;
                row["recipeWarning"] = err.what();
            }
        }
    } else if (installing)
        fail("version", "no active release for " + name);
    row["package"] = normalize_package(reg, row);
    return row;
}

Json registry_record(const string &registry, const string &name, const string &version,
                     const Path &folder) {
    if (package_registry(registry)) {
        (void)coordinate(registry + ":" + name + "@" + version);
        auto reg = catalog_registry(nullptr, Options{}, registry, Json::object(), folder);
        auto facts = upstream_package(reg, name, version, false);
        if (facts.value("yanked", false))
            fail("catalog", "this release has been withdrawn");
        auto &package = facts.at("package");
        Json record = {{"registry", registry}, {"name", name}, {"version", version}};
        copy_fields(record, package, {"source", "revision", "license", "homepage", registry});
        return record;
    }
    check_name(name);
    if (registry != "vcpkg" && registry != "xmake" && registry != "bcr" && registry != "conan")
        fail("catalog", "unknown package registry");
    if (registry == "vcpkg" && version.contains('#')) {
        auto i = version.find('#');
        check_name(version.substr(0, i));
        check_name(version.substr(i + 1));
    } else
        check_name(version);
    auto facts = registry == "conan" && folder.empty()
                     ? conan_package(conan_registry("conan", Json::object(), Options{}), name,
                                     version, false)
                     : catalog_source_detail(Source{registry, folder}, name, version);
    if (facts.value("yanked", false))
        fail("catalog", "this release has been withdrawn");
    Json record = {{"registry", registry}, {"name", name}, {"version", version}};
    for (auto key : {"source", "revision", "license", "homepage", "repository_url", "conan"})
        if (facts.contains(key))
            record[key] = facts.at(key);
    return record;
}
namespace {
struct Shortlist {
    const Options &settings;
    std::set<string> required;
    size_t unknown = 0, excluded = 0, warnings = 0;
    explicit Shortlist(const Options &options) : settings(options) {
        if (!options.dependency_alias.empty() &&
            !std::regex_match(options.dependency_alias, std::regex("[a-z][a-zA-Z0-9_-]{0,62}")))
            fail("arguments", "--for-dependency expects a local TOML dependency name");
        static const std::regex module(R"([a-zA-Z_][a-zA-Z0-9_]*(\.[a-zA-Z_][a-zA-Z0-9_]*)*)");
        if (options.modules.size() > 64)
            fail("arguments", "select up to 64 exported modules");
        for (const auto &name : options.modules) {
            if (name.size() > 256 || !std::regex_match(name, module))
                fail("arguments", "--provides expects a C++ module name");
            required.insert(name);
        }
    }

    bool active() const { return !required.empty() || !settings.dependency_alias.empty(); }

    // Keep module requests and the project's chosen alias local. Metadata
    // can shortlist a package. Only a separate trusted trial executes it.
    int annotate(Json &row) {
        const auto &package = row.at("package");
        auto release = row.value("release", Json::object());
        if (!release.is_object())
            release = Json::object();
        auto exports = release.value("exports", row.value("exports", Json(nullptr)));
        bool known = exports.is_array() && std::ranges::all_of(exports, [](const auto &item) {
                         return item.is_string();
                     });
        Strings missing;
        if (known)
            for (const auto &name : required)
                if (std::find(exports.begin(), exports.end(), Json(name)) == exports.end())
                    missing.push_back(name);
        bool warning = row.contains("recipeWarning") || row.contains("metadataWarning");
        warnings += warning;
        Json hint = {{"exportsStatus", !known             ? "unknown"
                                       : !missing.empty() ? "conflict"
                                                          : "declared"},
                     {"required", required},
                     {"exports", known ? exports : Json(nullptr)},
                     {"missing", missing},
                     {"metadataWarning", warning},
                     {"behavior", "not-run"},
                     {"targetVerification", "not-run"},
                     {"alternative", nullptr}};
        if (!known)
            ++unknown;
        if (!missing.empty())
            ++excluded;
        if (!settings.dependency_alias.empty() && missing.empty() &&
            !package.value("yanked", false) && !release.value("yanked", false) &&
            !package.value("version", "").empty()) {
            try {
                auto c = coordinate(package.at("locator"));
                if (!c.version.empty())
                    hint["alternative"] = settings.dependency_alias + "=" + c.str();
            } catch (const internal::Failure &) {
                // Some descriptive upstream records are not installable locators.
                hint["metadataWarning"] = true;
                if (!warning)
                    ++warnings;
            }
        }
        row["review"] = std::move(hint);
        return !missing.empty() ? -1 : known || required.empty() ? 0 : 1;
    }

    Json summary(const Json &errors, size_t available, size_t shown) const {
        return {{"scope", "catalog metadata only"},
                {"dependency", settings.dependency_alias},
                {"required", required},
                {"unknownExports", unknown},
                {"conflictingExports", excluded},
                {"metadataWarnings", warnings},
                {"sourceErrors", errors.size()},
                {"incomplete", !errors.empty() || warnings || unknown || shown < available},
                {"truncated", shown < available},
                {"behavior", "not-run"}};
    }
};
} // namespace

int catalog(const Options &opt) {
    if (!opt.catalog_inputs.empty() || !opt.catalog_store.empty() || !opt.catalog_database.empty())
        return local_catalog_query(opt);
    Shortlist shortlist(opt);
    const bool search = opt.command == "search";
    Strings registries = builtin_registries();
    std::unique_ptr<Project> project;
    try {
        project = std::make_unique<Project>(fs::current_path());
    } catch (const internal::Failure &e) {
        if (e.code != "project")
            throw;
    }
    if (project) {
        auto custom = registry_specs(*project);
        for (auto &[name, spec] : custom.items())
            registries.push_back(name);
    }
    bool standalone = !project && opt.index_dir.empty() && fs::is_regular_file("cx-registry.toml");
    auto selector = canonical_registry(opt.registry), arg = trim(opt.arg);
    auto target = opt.target.empty() ? host() : machine(opt.target);
    if (standalone && selector == "all" && !arg.contains(':'))
        selector = "cx-index";
    string at;
    if (auto pos = arg.find(':'); pos != string::npos) {
        auto prefix = canonical_registry(arg.substr(0, pos));
        if (std::find(registries.begin(), registries.end(), prefix) == registries.end())
            fail("catalog", "unknown registry: " + prefix);
        if (selector != "all" && selector != prefix)
            fail("catalog", "conflicting registry selections");
        selector = prefix;
        arg.erase(0, pos + 1);
    }
    if (arg.empty() && (!search || shortlist.required.empty()))
        fail("catalog", "enter a package name, keyword or --provides MODULE");
    if (!search) {
        if (arg.contains('/') && !arg.contains('@')) {
            auto format =
                project
                    ? registry_specs(*project).value(selector, Json::object()).value("format", "")
                    : "";
            if (selector == "conan" || format == "conan" || format == "conan-v2")
                arg[arg.find('/')] = '@';
        }
        if (auto pos = arg.rfind('@'); pos != string::npos) {
            at = arg.substr(pos + 1);
            arg.resize(pos);
            if (at.contains('#')) {
                static const std::regex revision("^[a-zA-Z0-9_+.-]+#([0-9]{1,9}|[0-9a-fA-F]{32}|[0-"
                                                 "9a-fA-F]{40}|[0-9a-fA-F]{64})$");
                if (!std::regex_match(at, revision))
                    fail("catalog", "invalid registry revision");
            } else if (!conan_range(at))
                check_name(at);
        }
        if (arg.contains('@'))
            (void)coordinate(selector + ":" + arg + "@stable");
        else
            check_name(arg);
    }
    if (selector != "all" && std::ranges::find(registries, selector) == registries.end())
        fail("registry", "unknown registry " + selector);
    string query = fold(arg);
    const bool all = selector == "all";
    Json counts = Json::object(), errors = Json::object(), items = Json::array();
    struct Hit {
        int score;
        string name, registry;
        Json row;
    };
    std::vector<Hit> hits;
    for (const auto &id : registries) {
        if (!all && id != selector)
            continue;
        try {
            auto query_options = opt;
            if (standalone && id == "cx-index")
                query_options.index_dir = ".";
            if (all && !opt.index_dir.empty() && !fs::is_directory(path(opt.index_dir) / id))
                fail("missing", "missing snapshot for " + id);
            Source source(open_registry(project.get(), query_options, id));
            if (!search) {
                auto item = upstream_package(source, arg, at, false, target);
                if (shortlist.active())
                    shortlist.annotate(item);
                items.push_back(std::move(item));
                continue;
            }
            auto rows = package_registry(source.format) ? catalog_listing(source, query, target)
                                                        : listing(source, query);
            counts[id] = rows.size();
            for (auto &row : rows) {
                auto name = fold(field(row, "name"));
                if (name.empty())
                    continue;
                int score = name == query             ? 0
                            : name.starts_with(query) ? 1
                            : name.contains(query)    ? 2
                                                      : 3;
                if (score == 3 && !fold(description(row)).contains(query))
                    continue;
                row["registry"] = id;
                row["package"] = normalize_package(source, row);
                if (shortlist.active()) {
                    auto rank = shortlist.annotate(row);
                    if (rank < 0 || (rank > 0 && query.empty()))
                        continue;
                    score += rank * 4;
                }
                hits.push_back({score, name, id, std::move(row)});
            }
        } catch (const internal::Failure &e) {
            if (!all)
                throw;
            if (e.code != "missing" || search || shortlist.active())
                errors[id] = clean(e.what());
        } catch (const std::exception &e) {
            if (!all)
                fail("catalog", id + ": " + clean(e.what()));
            errors[id] = clean(e.what());
        }
    }
    if ((!search && items.empty()) || (search && counts.empty()))
        fail("catalog", (!search ? "no matching package for " + arg : "no usable catalog") +
                            (errors.empty() ? "" : "\n" + errors.dump(2)));
    if (search) {
        std::sort(hits.begin(), hits.end(), [](const Hit &a, const Hit &b) {
            return std::tie(a.score, a.name, a.registry) < std::tie(b.score, b.name, b.registry);
        });
        for (auto &hit : hits) {
            if (items.size() >= static_cast<size_t>(opt.limit))
                break;
            items.push_back(std::move(hit.row));
        }
    }
    if (opt.json) {
        if (!search && !all)
            std::cout << items.at(0).dump(2) << "\n";
        else {
            Json result = {{"packages", items}, {"errors", errors}};
            if (search) {
                result["matches"] = hits.size();
                result["catalogSizes"] = counts;
            }
            if (shortlist.active())
                result["review"] =
                    shortlist.summary(errors, search ? hits.size() : items.size(), items.size());
            std::cout << result.dump(2) << "\n";
        }
    } else {
        for (const auto &item : items) {
            if (shortlist.active()) {
                const auto &hint = item.at("review");
                std::cout << "  exports " << hint.at("exportsStatus").get<string>() << "  ";
                if (hint.at("alternative").is_string())
                    std::cout << "--dependency " << hint.at("alternative").get<string>() << "  ";
            }
            if (!search) {
                print_info(item);
                continue;
            }
            std::cout << field(item, "registry") << ":" << field(item, "name");
            if (auto version = field(item, "latest_version"); !version.empty())
                std::cout << "@" << version;
            if (auto text = description(item); !text.empty())
                std::cout << "  " << text;
            std::cout << "\n";
        }
        if (search)
            std::cout << hits.size() << " match(es), " << items.size() << " shown\n";
        else
            std::cout << "Catalog metadata only. Conditional dependencies have not been resolved.\n";
    }
    if (!opt.json && shortlist.active())
        std::cout << "Metadata only. Behavior not run. Unknown exports " << shortlist.unknown
             << ", conflicting exports " << shortlist.excluded << ", metadata warnings "
             << shortlist.warnings << "\n";
    for (const auto &[id, error] : errors.items())
        std::cerr << "cx[partial] " << id << ": " << error.get<string>() << "\n";
    return 0;
}
} // namespace cx
