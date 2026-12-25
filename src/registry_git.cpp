#include "upstream.hpp"
#include "package_registry.hpp"
#include "locked_sources.hpp"
#include "conan.hpp"
#include "manifest.hpp"
#include "catalog_registry.hpp"
#include <algorithm>
#include <regex>

namespace cx {
namespace {
bool object_id(const string &s) {
    return (s.size() == 40 || s.size() == 64) &&
           s.find_first_not_of("0123456789abcdef") == string::npos;
}
string git_ref(string ref) {
    if (ref.empty())
        return "HEAD";
    static const std::regex pattern("^[a-zA-Z0-9_][a-zA-Z0-9_./+-]{0,254}$");
    if (!std::regex_match(ref, pattern) || ref.contains("..") || ref.contains("//") ||
        ref.contains("/.") || ref.ends_with('/') || ref.ends_with('.') || ref.ends_with(".lock"))
        fail("registry", "invalid Git revision");
    return ref;
}
string git_command(const Path &dir, Strings command, bool remote) {
    // Never check out an untrusted worktree or import its local Git configuration.
    Strings opts = {"-c", "core.hooksPath=" + u8(dir / "disabled-hooks"),
                    "-c", "init.templateDir=",
                    "-c", "protocol.allow=never",
                    "-c", remote ? "protocol.https.allow=always" : "protocol.file.allow=always",
                    "-c", "fetch.recurseSubmodules=false",
                    "-c", "fetch.fsckObjects=true",
                    "-c", "transfer.fsckObjects=true",
                    "-c", "maintenance.auto=false",
                    "-c", "credential.interactive=false",
                    "-c", "http.lowSpeedLimit=100",
                    "-c", "http.lowSpeedTime=30",
                    "-c", "http.sslVerify=true"};
    opts.insert(opts.end(), command.begin(), command.end());
    auto r = run_process(tool("git"), opts, dir);
    if (r.status)
        fail("git", "git " + command.front() + " failed: " + trim(r.err).substr(0, 1500));
    return trim(r.out);
}
string git_location(const string &url, const Path &root) {
    if (url.empty() || url.size() > 2048 || url.front() == '-' ||
        std::ranges::any_of(url, [](unsigned char c) { return c < 32 || c == 127; }))
        fail("git", "invalid Git URL");
    if (url.starts_with("https://")) {
        auto authority = url.substr(8, url.find('/', 8) - 8);
        if (authority.empty() || authority.contains('@') || url.contains('?') ||
            url.contains('#') || url.contains('\\') || url.contains(' '))
            fail("git", "use a credential-free HTTPS repository URL");
        return url;
    }
    string file = url.starts_with("file://") ? url.substr(7) : url;
#ifdef _WIN32
    if (file.size() > 3 && file[0] == '/' && file[2] == ':')
        file.erase(0, 1);
#endif
    if (file.empty() || file.starts_with("//") || file.starts_with("\\\\") ||
        file.contains("://") || (file.contains(':') && !path(file).is_absolute()) ||
        (url.starts_with("file://") && !path(file).is_absolute()))
        fail("git", "use HTTPS, file:/// or a local Git directory");
    return u8(fs::absolute(root / path(file)).lexically_normal());
}
Path subdirectory(const Path &base, const string &rel) {
    if (rel == "." || rel.empty())
        return base;
    auto dir = local(base, rel, "Git subdirectory");
    if (!fs::is_directory(dir))
        fail("git", "no such Git subdirectory: " + rel);
    return dir;
}
} // namespace
string git_archive_key(const Path &root, const string &url, const string &commit) {
    if (!object_id(commit))
        fail("locked", "invalid Git commit in lock");
    return ".cx/registries/" + hash(git_location(url, root)) + "/" + commit;
}
const Strings &builtin_registries() {
    static const Strings result = {"cx-index", "vcpkg", "xmake", "bcr", "conan",
                                   "homebrew", "conda-forge", "winget", "choco", "scoop"};
    return result;
}
bool upstream_locator(const Json &x) {
    return (x.is_string() && x.get_ref<const string &>().contains(':')) ||
           (x.is_object() && x.contains("git"));
}
Coordinate coordinate(const string &spec) {
    auto pos = spec.find(':'), ver = spec.find('@');
    if (pos == string::npos || pos > ver || spec.size() > 325)
        fail("registry", "expected REGISTRY:NAME[@VERSION]");
    if (ver != string::npos && spec.find('@', ver + 1) != string::npos)
        ver = spec.rfind('@');
    Coordinate c{canonical_registry(spec.substr(0, pos)), spec.substr(pos + 1, ver - pos - 1),
                 ver == string::npos ? "" : spec.substr(ver + 1)};
    static const std::regex alias("^[a-z][a-z0-9_-]{0,62}$"),
        part("^[A-Za-z0-9_+][a-zA-Z0-9_+.-]{0,127}(@[0-9][a-zA-Z0-9_.-]{0,31})?$"),
        version("^[A-Za-z0-9_+][a-zA-Z0-9_+.-]{0,127}(#([0-9]{1,9}|[0-9a-fA-F]{32}|[0-9a-fA-F]{40}|"
                "[0-9a-fA-F]{64}))?$");
    if (!std::regex_match(c.registry, alias) || !std::regex_match(c.name, part) ||
        c.name.ends_with('.') ||
        (ver != string::npos &&
         ((!std::regex_match(c.version, version) && !conan_range(c.version)) ||
          c.version.ends_with('.'))))
        fail("registry", "invalid registry coordinate " + spec);
    return c;
}
Json registry_specs(const Project &p) {
    auto sources = p.meta.value("registries", Json::object());
    for (auto &[name, _] : sources.items())
        if (std::ranges::find(builtin_registries(), name) != builtin_registries().end() ||
            name == "all" || name == "git" || name == "host" || canonical_registry(name) != name)
            fail("registry", "reserved registry name " + name);
    return sources;
}
string detect_registry(const Path &base, const string &requested) {
    if (requested != "auto" && !requested.empty())
        return canonical_registry(requested);
    if (fs::is_regular_file(base / "cx-registry.toml")) {
        auto descriptor = local(base, "cx-registry.toml", "registry descriptor");
        if (fs::file_size(descriptor) > 65536)
            fail("registry", "oversized registry descriptor");
        auto d = parse_toml(read(descriptor), u8(descriptor));
        if (d.value("format", "") != "cx-registry/1")
            fail("registry", "unsupported cx-registry.toml format");
        return "cx-index";
    }
    if (fs::is_regular_file(base / "versions/baseline.json") && fs::is_directory(base / "ports"))
        return "vcpkg";
    if (fs::is_directory(base / "recipes"))
        for (const auto &dir : fs::directory_iterator(local(base, "recipes", "registry recipes")))
            if (!dir.is_symlink() && dir.is_directory() &&
                fs::is_regular_file(dir.path() / "config.yml"))
                return "conan";
    if (fs::is_directory(base / "modules"))
        return "bcr";
    if (fs::is_regular_file(base / "index.json")) {
        auto file = local(base, "index.json", "registry");
        if (fs::file_size(file) > 32 * 1024 * 1024)
            fail("registry", "oversized index");
        auto index = Json::parse(read(file), nullptr, false);
        if (index.is_object() && index.value("format", "") == "cx-index/1")
            return "cx-index";
        if (index.contains("packages") && index.at("packages").is_array())
            return "xmake";
    }
    if (fs::is_regular_file(base / "cx.toml"))
        return "cx";
    if (auto type = catalog_layout(base); !type.empty())
        return type;
    if (fs::is_directory(base / "packages"))
        return "xmake";
    fail("registry", "unrecognized registry layout, select its format explicitly with --format");
}
Registry git_snapshot(const Path &root, const Options &o, const string &name, const Json &spec,
                      const string &revision) {
    auto base = o.registry_base.empty() ? root : o.registry_base;
    string url = spec.at("git"), location = git_location(url, base);
    bool remote = location.starts_with("https://");
    auto id = hash(location), ref = git_ref(spec.value("ref", "HEAD"));
    auto pin = revision;
    if (pin.empty() && o.git_pins.contains(id + "@" + ref))
        pin = o.git_pins.at(id + "@" + ref);
    if (pin.empty() && object_id(ref))
        pin = ref;
    if (!pin.empty() && !object_id(pin))
        fail("locked", "invalid Git commit in lock");
    if (o.command == "plan")
        fail("source", "run cx pkg fetch to populate Git sources");
    auto here = std::make_shared<Temp>();
    // A preview stages the edited manifest in a temporary project. Read its
    // caller's existing Git snapshots without publishing anything into them.
    auto cache = local(o.dry ? base : root, ".cx/registries/" + id, "registry cache");
    auto current = cache / ("ref-" + hash(ref));
    if (pin.empty() && o.offline && fs::is_regular_file(current) && !fs::is_symlink(current) &&
        fs::file_size(current) < 128) {
        pin = trim(read(current));
        if (!object_id(pin))
            fail("integrity", "invalid cached registry revision");
    }
    string commit = pin;
    Path tar;
    if (!pin.empty() && fs::is_regular_file(cache / (pin + ".tar"))) {
        tar = cache / (pin + ".tar");
        auto checksum = cache / (pin + ".sha256");
        if (fs::is_symlink(tar) || fs::is_symlink(checksum) || !fs::is_regular_file(checksum) ||
            fs::file_size(checksum) > 128 || fs::file_size(tar) > 512ull * 1024 * 1024 ||
            file_hash(tar) != trim(read(checksum)))
            fail("integrity", "damaged Git archive cache for " + pin);
    } else {
        if (o.offline && remote)
            fail("offline", "no cached Git snapshot for " + name + "@" + (pin.empty() ? ref : pin));
        if (!remote && !fs::is_directory(path(location)))
            fail("git", "local Git repository not found: " + url);
        auto dir = here->dir / "repo";
        fs::create_directory(dir);
        auto git = [&](Strings args) { return git_command(dir, std::move(args), remote); };
        git({"init", "--quiet", "--bare", "--template="});
        git({"fetch", "--quiet", "--no-tags", "--depth=1", "--no-recurse-submodules", "--",
             location, pin.empty() ? ref : pin});
        commit = git({"rev-parse", "--verify", "FETCH_HEAD^{commit}"});
        if (!object_id(commit) || (!pin.empty() && pin != commit))
            fail("integrity", "Git did not return the requested commit");
        tar = here->dir / "snapshot.tar";
        git({"archive", "--format=tar", "--output=" + u8(tar), commit});
        if (fs::file_size(tar) > 512ull * 1024 * 1024)
            fail("registry", "Git snapshot exceeds 512 MiB");
        if (!o.dry) {
            fs::create_directories(cache);
            Lock lock(cache / "snapshot.lock");
            auto to = cache / (commit + ".tar"), scratch = cache / ("incoming-" + nonce());
            if (fs::is_symlink(to) || fs::is_symlink(current))
                fail("path", "symlink in registry cache");
            if (!fs::exists(to)) {
                fs::copy_file(tar, scratch);
                fs::rename(scratch, to);
            } else if (file_hash(to) != file_hash(tar))
                fail("integrity", "inconsistent Git archive for " + commit);
            write(cache / (commit + ".sha256"), file_hash(tar) + "\n");
            if (revision.empty())
                write(current, commit + "\n");
        }
    }
    auto relative = spec.value("path", ".");
    auto requested = canonical_registry(spec.value("format", "auto"));
    if (relative != "." && !relative.empty())
        (void)local(here->dir, relative, "Git subdirectory");
    Path dir;
    string format;
    std::shared_ptr<const GitDocuments> docs;
    if (requested != "cx" && requested != "cx-index") {
        auto prefix = relative == "." || relative.empty() ? string{} : relative + "/";
        docs = std::make_shared<const GitDocuments>(index_git_archive(tar, prefix));
        auto contains = [&](const string &prefix) {
            auto i = docs->lower_bound(prefix);
            return i != docs->end() && i->first.starts_with(prefix);
        };
        if (requested != "auto" && !requested.empty() && !docs->empty())
            format = requested;
        else if (!docs->contains("cx-registry.toml")) {
            if (docs->contains("versions/baseline.json") && contains("ports/"))
                format = "vcpkg";
            else if (contains("recipes/") && std::ranges::any_of(*docs, [](const auto &entry) {
                         const auto &s = entry.first;
                         return s.starts_with("recipes/") && s.ends_with("/config.yml") &&
                                std::ranges::count(s, '/') == 2;
                     }))
                format = "conan";
            else if (contains("modules/"))
                format = "bcr";
            else if (docs->contains("index.json")) {
                auto &index = docs->at("index.json");
                if (index.size() > 32 * 1024 * 1024)
                    fail("registry", "oversized index");
                auto data = Json::parse(index, nullptr, false);
                if (data.contains("packages") && data.at("packages").is_array())
                    format = "xmake";
            }
            if (format.empty() && !docs->contains("cx.toml") && !docs->contains("index.json"))
                format = catalog_layout({}, docs.get());
            if (format.empty() && !docs->contains("cx.toml") && !docs->contains("index.json") &&
                contains("packages/"))
                format = "xmake";
        }
    }
    if (format.empty()) {
        docs.reset();
        extract_archive(tar, here->dir / "snapshot", true);
        dir = subdirectory(here->dir / "snapshot", relative);
        format = detect_registry(dir, requested);
    } else {
        dir = here->dir / "snapshot";
        fs::create_directory(dir);
    }
    Json origin = {{"transport", "git"}, {"git", url},       {"ref", ref},
                   {"commit", commit},   {"path", relative}, {"format", format}};
    return {name, format, dir, origin, here, docs, {}, true, o.dry};
}
Registry open_registry(const Project *p, const Options &o, const string &name, const string &pin) {
    if (p) {
        auto specs = registry_specs(*p);
        if (specs.contains(name)) {
            const auto &spec = specs.at(name);
            if (spec.value("format", string{}) == "catalog")
                return local_catalog_registry(p, o, name, spec);
            if (spec.contains("url")) {
                Path mirror;
                if (!o.index_dir.empty()) {
                    mirror = fs::absolute(path(o.index_dir));
                    if (fs::is_directory(mirror / name))
                        mirror = local(mirror, name, "Conan registry snapshot");
                    if (spec.at("format") == "conan-v2" && !fs::is_directory(mirror / "v2/conans"))
                        fail("registry", "missing Conan v2 mirror for " + name);
                }
                if (spec.at("format") != "conan-v2")
                    return catalog_registry(p, o, name, spec, mirror);
                return conan_registry(name, spec, o, mirror);
            }
            return git_snapshot(p->root, o, name, spec, pin);
        }
    }
    if (std::ranges::find(builtin_registries(), name) == builtin_registries().end())
        fail("registry", "unknown registry: " + name);
    Path dir;
    if (!o.index_dir.empty()) {
        dir = fs::absolute(path(o.index_dir));
        if (fs::is_directory(dir / name))
            dir = local(dir, name, "registry snapshot");
        if (!fs::is_directory(dir))
            fail("registry", "missing snapshot for " + name);
    }
    if (package_registry(name))
        return catalog_registry(p, o, name, Json::object(), dir);
    if (dir.empty() && name != "cx-index" && o.offline)
        fail("offline", "provide --index-dir, use a cached Git registry or fetch from a lock");
    if (name == "conan" && (dir.empty() || fs::is_directory(dir / "v2/conans")))
        return conan_registry(name, Json::object(), o, dir);
    return {name,
            name,
            dir,
            {{"transport", dir.empty() ? (name == "cx-index" ? "installed" : "https") : "snapshot"},
             {"format", name}}};
}
Json git_release(const Path &dir, const string &name, const string &version) {
    if (!fs::is_regular_file(dir / "cx.toml"))
        fail("registry", "Git package needs cx.toml and src/, or select a package using --path");
    auto doc = read_manifest(dir);
    if (doc.contains("workspace"))
        fail("registry", "select a package below this workspace with --path");
    auto cfg = check_manifest(doc, dir / "cx.toml", false);
    string actual = cfg.at("name"), v = cfg.at("version");
    if ((!name.empty() && name != actual) || (!version.empty() && version != v))
        fail("identity",
             "Git project exports " + actual + "@" + v + ", expected " + name + "@" + version);
    if (fs::exists(dir / "src/main.cpp") || cfg.contains("native") ||
        !cfg.value("generate", Json::object()).empty() ||
        !cfg.value("buildDependencies", Json::object()).empty())
        fail("registry", "Git dependencies must be libraries without build-time programs");
    Json deps = cfg.value("dependencies", Json::object());
    if (cfg.contains("privateDependencies"))
        deps.update(cfg.at("privateDependencies"));
    return {{"name", actual},
            {"version", v},
            {"dependencies", deps},
            {"exports", cfg.value("exports", Strings{})},
            {"cpp", cfg.value("cpp", 23)},
            {"metadataTarget", host().id},
            {"source", {{"project", actual}, {"path", "."}, {"sha256", source_digest(dir)}}}};
}
Json git_dependency(const Project &p, Options &o, string &alias) {
    bool named = !o.git_url.empty();
    auto url = named ? o.git_url : o.arg;
    Json spec = {{"git", url}};
    if (!o.git_ref.empty())
        spec["ref"] = o.git_ref;
    if (!o.git_path.empty())
        spec["path"] = o.git_path;
    auto id = named ? o.arg.substr(0, o.arg.find('@')) : "";
    auto v = named && o.arg.contains('@') ? o.arg.substr(o.arg.find('@') + 1) : "";
    auto repo = git_snapshot(p.root, o, "git", spec);
    if (repo.format != "cx")
        fail("registry", "use cx registry manage add NAME URL for a multi-package index");
    auto rel = git_release(repo.directory, id, v);
    auto name = rel.at("name").get<string>();
    alias = o.dependency_alias.empty() ? name : o.dependency_alias;
    if (alias != name)
        spec["package"] = name;
    if (!v.empty())
        spec["version"] = v;
    auto key = hash(git_location(url, p.root)) + "@" + repo.provenance.at("ref").get<string>();
    o.git_pins[key] = repo.provenance.at("commit");
    return spec;
}
Registry git_package_source(const Registry &r, const Path &root, const Options &o,
                            const Json &release) {
    auto &s = release.at("source");
    if (s.contains("git")) {
        auto url = s.at("git").get<string>();
        if (!url.starts_with("https://") && r.provenance.value("git", "").starts_with("https://"))
            fail("registry", "remote registries cannot refer to local repositories");
        if (!object_id(s.value("commit", "")))
            fail("registry", "Git release must pin a full commit");
        Json spec = {{"git", url},
                     {"ref", s.value("ref", "HEAD")},
                     {"path", s.value("path", ".")},
                     {"format", "cx"}};
        return git_snapshot(root, o, r.name, spec, s.at("commit"));
    }
    if (r.format == "cx")
        return r;
    auto base = local(r.directory, "sources/" + s.at("project").get<string>(), "index project");
    auto folder = subdirectory(base, s.at("path"));
    return {r.name, "cx", folder, r.provenance, r.storage};
}
} // namespace cx
