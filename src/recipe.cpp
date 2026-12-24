#include "conan.hpp"
#include "cmake_frontend.hpp"
#include "upstream.hpp"
#include "catalog_registry.hpp"
#include "package_registry.hpp"
#include <algorithm>
#include <cctype>
#include <regex>
#include <sstream>
namespace cx {
namespace {
// A lexical reader for literal Lua and Starlark metadata. Portfiles are
// parsed with the CMake lexer. None of these recipes are executed.
struct Call {
    string name;
    Strings args;
};
using Calls = std::vector<Call>;
Calls calls(const string &data, bool lua = false) {
    if (data.size() > 2 * 1024 * 1024)
        fail("recipe", "declaration exceeds 2 MiB");
    Calls result;
    size_t i = 0;
    auto skip = [&]() {
        while (i < data.size()) {
            if (std::isspace(static_cast<unsigned char>(data[i])) || data[i] == ',') {
                i++;
                continue;
            }
            if (data[i] == '#' || (lua && data.compare(i, 2, "--") == 0)) {
                i = data.find('\n', i);
                if (i == string::npos)
                    i = data.size();
                continue;
            }
            break;
        }
    };
    auto word = [&]() -> string {
        auto start = i;
        if (data[i] == '"' || data[i] == '\'') {
            char q = data[i++];
            string value;
            while (i < data.size() && data[i] != q) {
                if (data[i] == '\\' && i + 1 < data.size())
                    ++i;
                value.push_back(data[i++]);
            }
            if (i == data.size())
                fail("recipe", "unterminated literal");
            ++i;
            return value;
        }
        if (data[i] == '(' || data[i] == ')' || data[i] == '=' || data[i] == '{' ||
            data[i] == '}') {
            ++i;
            return data.substr(start, 1);
        }
        while (i < data.size() && !std::isspace(static_cast<unsigned char>(data[i])) &&
               !std::string_view("(),=\"'").contains(data[i]))
            ++i;
        if (i == start)
            ++i;
        return data.substr(start, i - start);
    };
    for (;;) {
        skip();
        if (i >= data.size())
            break;
        auto key = word();
        skip();
        if (i >= data.size() || data[i] != '(')
            continue;
        ++i;
        if (lua && (key == "on_install" || key == "on_load" || key == "on_test" ||
                    key == "before_install"))
            break;
        Call cmd{key, {}};
        int depth = 1;
        while (depth && i < data.size()) {
            skip();
            if (i >= data.size())
                break;
            const char next = data[i];
            auto token = word();
            if (next == '(')
                ++depth;
            else if (next == ')')
                --depth;
            else
                cmd.args.push_back(std::move(token));
            if (cmd.args.size() > 8192 || depth > 256)
                fail("recipe", "overly complex declaration");
        }
        if (depth != 0)
            fail("recipe", "unterminated declaration " + key);
        if (result.size() >= 20000)
            fail("recipe", "too many declarations");
        result.push_back(std::move(cmd));
    }
    return result;
}
string after(const Strings &args, const string &key) {
    for (size_t i = 0; i + 1 < args.size(); ++i)
        if (args[i] == key)
            return args.at(
                i + 1 < args.size() && args[i + 1] == "=" && i + 2 < args.size() ? i + 2 : i + 1);
    return {};
}
string replace(string input, const string &key, const string &value) {
    for (size_t p = 0; (p = input.find(key, p)) != string::npos; p += value.size())
        input.replace(p, key.size(), value);
    return input;
}
bool newer(const string &a, const string &b) {
    auto parts = [](const string &v) {
        string s = v.starts_with("v") ? v.substr(1) : v;
        std::vector<int> result;
        std::istringstream stream(s);
        int n = 0;
        while (stream >> n) {
            result.push_back(n);
            if (stream.get() != '.')
                break;
        }
        return result;
    };
    return parts(a) > parts(b);
}
string xmake_dir(const string &name) { return "packages/" + name.substr(0, 1) + "/" + name + "/"; }
Json lua_info(const Registry &r, const string &name) {
    auto text = registry_text(r, xmake_dir(name) + "xmake.lua");
    auto parsed = calls(text, true);
    Json doc = {{"versions", Json::array()}, {"deps", Json::array()},
                {"urls", Json::array()},     {"patches", Json::array()},
                {"hashes", Json::object()},  {"recipeSha256", hash(text)}};
    string latest;
    for (auto &[key, args] : parsed) {
        if (args.empty())
            continue;
        if (key == "package" && args[0] != name)
            fail("registry", "Xmake package identity mismatch for " + name);
        if (key == "package")
            doc["name"] = args[0];
        if (key == "set_homepage" || key == "set_license" || key == "set_description" ||
            key == "set_kind")
            doc[key.substr(4)] = args[0];
        if (key == "set_urls")
            doc["urls"] = Json::array();
        if (key == "add_urls" || key == "set_urls")
            for (const auto &url : args) {
                if (url == "{")
                    break;
                if (url.starts_with("https://") && !url.ends_with(".git"))
                    doc["urls"].push_back(url);
            }
        if (key == "add_deps")
            for (auto &dep : args) {
                if (dep == "{" || dep == "=")
                    break;
                doc["deps"].push_back(dep);
            }
        if (key == "add_versions" && args.size() >= 2 && args[0].size() <= 128 &&
            args[1].size() == 64) {
            if (doc["hashes"].contains(args[0]) && doc["hashes"].at(args[0]) != args[1])
                fail("recipe", "multiple hashes for " + args[0]);
            if (!doc["hashes"].contains(args[0]))
                doc["versions"].push_back(args[0]);
            doc["hashes"][args[0]] = args[1];
            if (latest.empty() || newer(args[0], latest))
                latest = args[0];
        }
        if (key == "add_patches" && args.size() >= 3) {
            Json patch = {{"range", args[0]}, {"strip", 1}, {"integrity", "sha256:" + args.back()}};
            if (args[1].starts_with("https://"))
                patch["url"] = args[1];
            else {
                Strings parts;
                for (size_t i = 1; i + 1 < args.size(); ++i)
                    if (args[i] != "path.join" && args[i] != "os.scriptdir")
                        parts.push_back(args[i]);
                patch["file"] = xmake_dir(name) + join(parts, "/");
            }
            doc["patches"].push_back(patch);
        }
    }
    if (!doc.contains("name"))
        fail("recipe", "missing Xmake package declaration for " + name);
    doc["latest_version"] = latest;
    return doc;
}
void mirror(Json &urls, const string &url) {
    if (!url.starts_with("https://"))
        return;
    if (url.starts_with("https://github.com/") && url.contains("/archive/") &&
        url.ends_with(".tar.gz")) {
        auto path = url.substr(19);
        auto cut = path.find("/archive/");
        if (cut != string::npos)
            urls.push_back("https://codeload.github.com/" + path.substr(0, cut) + "/tar.gz/" +
                           path.substr(cut + 9, path.size() - (cut + 9) - 7));
    }
    urls.push_back(url);
}
Json vcpkg_recipe(const Registry &registry, const Json &row, const string &version) {
    string name = row.at("name");
    if (row.at("latest_version") != version && !row.contains("portDirectory"))
        fail("recipe", "vcpkg " + name + "@" + version +
                           " needs the matching port tree or a registry pinned to its revision");
    auto base = row.value("portDirectory", "ports/" + name + "/");
    auto text = registry_text(registry, base + "portfile.cmake");
    if (text.size() > 2 * 1024 * 1024)
        fail("recipe", "portfile exceeds 2 MiB");
    auto parsed = migration::cmake::parse(text, base + "portfile.cmake");
    Json result = {{"recipeSha256", hash(text)},
                   {"stripPrefix", "auto"},
                   {"patches", Json::array()},
                   {"urls", Json::array()}};
    std::map<string, Json> downloads;
    bool found = false;
    for (auto &command : parsed) {
        const auto &key = command.name;
        Strings args;
        for (auto &arg : command.args)
            args.push_back(std::move(arg.text));
        if (key == "vcpkg_download_distfile" && !args.empty()) {
            downloads[string("$") + "{" + args[0] + "}"] = {
                {"url", after(args, "URLS")},
                {"integrity", "sha512:" + after(args, "SHA512")},
                {"strip", 1}};
        }
        if (key != "vcpkg_from_github" && key != "vcpkg_from_gitlab" &&
            key != "vcpkg_from_sourceforge")
            continue;
        if (found)
            fail("recipe", "multiple conditional source declarations in " + name);
        found = true;
        auto repo = after(args, "REPO"), ref = after(args, "REF"), sha = after(args, "SHA512");
        ref = replace(ref,
                      "$"
                      "{VERSION}",
                      version.substr(0, version.find('#')));
        static const std::regex slug("[A-Za-z0-9_+.-]+/[A-Za-z0-9_+.-]+"), tag("[A-Za-z0-9_+./-]+");
        if (ref.size() > 256 || repo.size() > 256 || !std::regex_match(repo, slug) ||
            !std::regex_match(ref, tag) || ref.contains("..") || repo.contains("..") ||
            sha.size() != 128)
            fail("recipe", "not a literal pinned GitHub/GitLab release: " + name);
        if (key == "vcpkg_from_github")
            mirror(result["urls"], "https://github.com/" + repo + "/archive/" + ref + ".tar.gz");
        else if (key == "vcpkg_from_gitlab" && after(args, "GITLAB_URL") == "https://gitlab.com")
            result["urls"].push_back("https://gitlab.com/" + repo + "/-/archive/" + ref + "/" +
                                     repo.substr(repo.find('/') + 1) + "-" + ref + ".tar.gz");
        else
            fail("recipe", "unsupported source provider for " + name);
        result["integrity"] = "sha512:" + sha;
        result["ref"] = ref;
        bool patches = false;
        for (auto &arg : args) {
            if (arg == "PATCHES") {
                patches = true;
                continue;
            }
            if (!patches)
                continue;
            if (downloads.contains(arg))
                result["patches"].push_back(downloads.at(arg));
            else if (arg.ends_with(".patch") || arg.ends_with(".diff"))
                result["patches"].push_back({{"file", base + arg}, {"strip", 1}});
            else if (arg == "HEAD_REF" || arg == "SHA512" || arg == "REF" || arg == "REPO")
                break;
            else
                fail("recipe", "cannot resolve patch declaration " + arg);
        }
    }
    if (!found)
        fail("recipe", "no supported source declaration for " + name);
    return result;
}
} // namespace
Json xmake_manifest(const Registry &r, const string &name) { return lua_info(r, name); }

Json translate_recipe(const Registry &r, const Json &row, const string &version, bool installing) {
    auto name = row.at("name").get<string>();
    Json result = {{"patches", Json::array()},
                   {"urls", Json::array()},
                   {"stripPrefix", "auto"},
                   {"dependencies", Json::array()}};
    if (r.format == "vcpkg")
        return vcpkg_recipe(r, row, version);
    if (r.format == "bcr") {
        auto base = "modules/" + name + "/" + version + "/";
        if (!row.contains("source"))
            fail("recipe", "missing source metadata for " + name);
        auto &doc = row.at("source");
        auto raw = registry_text(r, base + "source.json");
        auto ordered = nlohmann::ordered_json::parse(raw);
        if (Json(ordered) != doc)
            fail("stale", "BCR source changed during query");
        result["recipeSha256"] = hash(raw);
        if (doc.value("type", "archive") != "archive")
            fail("recipe", "BCR source is not an archive");
        mirror(result["urls"], doc.value("url", ""));
        for (auto &url : doc.value("mirror_urls", Strings{}))
            mirror(result["urls"], url);
        result["stripPrefix"] = doc.value("strip_prefix", "");
        result["integrity"] = doc.value("integrity", "");
        for (string kind : {"overlay", "patches"}) {
            if (!ordered.contains(kind))
                continue;
            for (auto &[rel, sha] : ordered.at(kind).items()) {
                Json item = {{"file", base + kind + "/" + rel},
                             {"integrity", sha.get<string>()},
                             {"strip", doc.value("patch_strip", 0)}};
                if (kind == "overlay")
                    item["overlay"] = rel;
                result["patches"].push_back(item);
            }
        }
        try {
            auto mod = registry_text(r, base + "MODULE.bazel");
            result["moduleSha256"] = hash(mod);
            for (auto &[key, args] : calls(mod)) {
                auto package = after(args, "name"), v = after(args, "version");
                if (key == "module" && (!package.empty() && package != name))
                    fail("registry", "BCR module name disagrees");
                if (key != "bazel_dep" || package.empty())
                    continue;
                // Bazel toolchains, build rules and license metadata stay in
                // provenance. They are not libraries for the target linker.
                string role = package == "platforms" || package == "package_metadata" ||
                                      package.starts_with("rules_") || package.starts_with("bazel_")
                                  ? "build"
                              : after(args, "dev_dependency") == "True" ? "dev"
                                                                        : "target";
                result["dependencies"].push_back({{"name", package},
                                                  {"version", v},
                                                  {"role", role},
                                                  {"alias", after(args, "repo_name")}});
            }
        } catch (const internal::Failure &e) {
            if (e.code != "missing")
                throw;
            result["dependencyMetadata"] = "missing";
        }
    } else if (r.format == "xmake") {
        auto doc = lua_info(r, name);
        result["recipeSha256"] = doc.at("recipeSha256");
        if (!doc.at("hashes").contains(version))
            fail("recipe", "no literal SHA-256 for " + name + "@" + version);
        result["integrity"] = "sha256:" + doc.at("hashes").at(version).get<string>();
        auto plain = version.starts_with("v") ? version.substr(1) : version;
        for (auto &entry : doc.at("urls")) {
            auto url = replace(entry.get<string>(), "$(version)", version);
            url = replace(url, "$(version:sub(2))", plain);
            if (!url.contains("$("))
                mirror(result["urls"], url);
        }
        for (auto &item : doc.at("patches")) {
            if (item.at("range") == version || item.at("range") == plain || item.at("range") == "*")
                result["patches"].push_back(item);
            else if (installing &&
                     item.at("range").get<string>().find_first_of("><~^") != string::npos)
                fail("recipe", "Xmake patch uses an unresolved version condition");
        }
        result["deps"] = doc.at("deps");
    }
    if (installing && (result.at("urls").empty() || result.value("integrity", "").empty()))
        fail("recipe", "missing a verified HTTPS archive for " + name);
    return result;
}
Json normalize_package(const Registry &r, const Json &row) {
    if (r.format == "catalog") return normalize_catalog_package(r, row);
    string name = row.at("name");
    auto version = row.value("version", row.value("latest_version", ""));
    auto locator = r.name + ":" + name + (version.empty() ? "" : "@" + version);
    Json out = {{"format", "cx-package/1"},
                {"registry", r.name},
                {"provider", r.format},
                {"name", name},
                {"version", version},
                {"locator", locator},
                {"provenance", r.provenance},
                {"dependencies", Json::array()},
                {"releases", Json::array()},
                {"source", nullptr},
                {"yanked", row.value("yanked", false)}};
    for (auto k : {"license", "description", "homepage", "supports", "platforms", "features",
                   "default-features", "configs", "owner", "revision", "bindings", "recipeWarning",
                   "metadataWarning", "conan", "packageType", "settings", "optionNames",
                   "optionDefaults", "booleanOptions"})
        if (row.contains(k))
            out[k] = row.at(k);
    if (package_registry(r.format) && row.contains(r.format))
        out[r.format] = row.at(r.format);
    auto &deps = out["dependencies"];
    auto recipe = row.value("recipe", Json::object());
    if (!recipe.empty()) {
        out["source"] = recipe;
        out["source"].erase("dependencies");
        out["source"].erase("deps");
    }
    const auto withdrawn = row.value("yanked_versions", Json::object());
    std::map<string, Json> revisions;
    for (auto &v : row.value("revisions", Json::array())) {
        for (string key : {"version", "version-string", "version-date", "version-semver"}) {
            if (!v.contains(key))
                continue;
            auto release = v.at(key).get<string>();
            auto n = v.value("port-version", 0);
            revisions[release + (n ? "#" + std::to_string(n) : "")] = {
                {"scheme", key}, {"portVersion", n}, {"tree", v.value("git-tree", "")}};
            break;
        }
    }
    for (auto &v : row.value("versions", Strings{})) {
        Json release = {{"version", v}, {"yanked", withdrawn.contains(v)}};
        if (withdrawn.contains(v))
            release["reason"] = withdrawn.at(v);
        if (revisions.contains(v))
            release.update(revisions.at(v));
        out["releases"].push_back(release);
    }
    if (row.contains("release")) {
        auto &release = row.at("release");
        out["yanked"] = release.value("yanked", false);
        out["source"] = release.at("source");
        for (auto &[key, value] : release.at("dependencies").items()) {
            Json dep = {{"name", key}, {"alias", key}, {"role", "target"}, {"version", value}};
            if (value.is_object())
                dep.update(value);
            deps.push_back(dep);
        }
    } else if (r.format == "vcpkg") {
        for (auto &raw : row.value("dependencies", Json::array())) {
            auto v = raw.is_string() ? Json{{"name", raw}} : raw;
            v["role"] = v.value("host", false) ? "host" : "target";
            if (v.contains("platform"))
                v["condition"] = v.at("platform");
            deps.push_back(v);
        }
    } else if (r.format == "bcr" || r.format == "conan" || package_registry(r.format)) {
        deps = recipe.value("dependencies", Json::array());
        if (r.format == "conan")
            conan_options(out, Json::object());
    } else if (r.format == "xmake") {
        for (auto &v : recipe.value("deps", row.value("deps", Json::array()))) {
            if (!v.is_string())
                continue;
            string raw = v.get<string>();
            auto sep = raw.find(' ');
            auto key = raw.substr(0, sep);
            string role = key == "cmake" || key == "ninja" || key == "meson" ||
                                  key == "pkg-config" || key == "autoconf" || key == "xmake"
                              ? "build"
                              : "target";
            deps.push_back({{"name", key},
                            {"role", role},
                            {"version", sep == string::npos ? "" : raw.substr(sep + 1)},
                            {"declaration", raw}});
        }
    }
    return out;
}
} // namespace cx
