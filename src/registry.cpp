#include "upstream.hpp"
#include <iostream>
#include "package_registry.hpp"
#include "homebrew.hpp"
#include "conan.hpp"
#include "manifest.hpp"
#include "catalog_registry.hpp"
#include <algorithm>
#include <functional>
#include <regex>

namespace cx {
namespace {
Json specification(const Options &o, const string &url) {
    if (url.empty())
        fail("registry", "expected a Git repository or HTTPS registry URL");
    if (o.registry_format == "catalog") {
        if (o.action != "add" || !o.git_ref.empty() || !o.git_path.empty() || !o.source.empty() ||
            url.contains("://"))
            fail("arguments", "catalog needs registry add NAME LOCAL_PATH --format catalog without Git or scope options");
        return {{"format", "catalog"}, {"path", url}};
    }
    if (o.registry_format.ends_with("-api")) {
        if (o.action != "add" || !o.git_ref.empty() || !o.git_path.empty() || !o.source.empty())
            fail("arguments", "HTTPS catalogs require registry add without Git options or --scope");
        return {{"url", url}, {"format", o.registry_format}};
    }
    if (o.registry_format == "conan-v2") {
        if (o.action != "add" || !o.git_ref.empty() || !o.git_path.empty())
            fail("arguments", "conan-v2 needs registry add without Git options");
        Json spec = {{"url", url}, {"format", "conan-v2"}};
        if (!o.source.empty()) {
            auto slash = o.source.find('/');
            if (slash == string::npos)
                fail("conan", "expected --scope user/channel");
            spec["user"] = o.source.substr(0, slash);
            spec["channel"] = o.source.substr(slash + 1);
        }
        return spec;
    }
    if (!o.source.empty())
        fail("arguments", "--scope needs --format conan-v2");
    Json spec = {{"git", url}};
    if (!o.git_ref.empty())
        spec["ref"] = o.git_ref;
    if (!o.git_path.empty())
        spec["path"] = o.git_path;
    if (!o.registry_format.empty())
        spec["format"] = o.registry_format;
    return spec;
}
void check_alias(const string &name) {
    static const std::regex label("^[a-z][a-z0-9_-]{0,62}$");
    if (!std::regex_match(name, label) || canonical_registry(name) != name || name == "git" ||
        name == "all" || name == "host" ||
        std::ranges::find(builtin_registries(), name) != builtin_registries().end())
        fail("registry", "invalid or reserved registry name: " + name);
}
Path project_root(const Options &o) {
    auto dir = o.index_dir;
    if (dir.empty() && o.action == "check")
        dir = o.arg;
    if (dir.empty())
        dir = ".";
    return fs::absolute(path(dir)).lexically_normal();
}
void initialize(const Options &o, Json &report) {
    auto root = fs::absolute(path(o.arg.empty() ? "." : o.arg)).lexically_normal();
    auto name = o.project_id.empty() ? "packages" : o.project_id;
    check_alias(name);
    if (fs::is_symlink(root) || (fs::exists(root) && !fs::is_directory(root)))
        fail("registry", "expected a directory");
    auto contents = std::map<string, string>{
        {"cx-registry.toml", "format = \"cx-registry/1\"\nname = \"" + name + "\"\n"},
        {"index.json", Json{{"format", "cx-index/1"}, {"packages", Json::object()}}.dump(2) + "\n"},
        {".gitignore", "/.cx/\n/.cx-index.lock\n"},
        {".gitattributes", "/sources/** -text -export-ignore -export-subst\n"},
        {"README.md",
         "# " + name +
             "\n\nThis is a standalone CX package registry. Commit `cx-registry.toml`, "
             "`index.json` and any published `sources/` together.\n\n"
             "```sh\ncx registry link https://example.org/libabc.git --ref v1.0.0 --owner team\ncx "
             "registry check --json\n```\n\n"
             "In a consuming project, run `cx registry add " +
             name + " <repository-url>` and `cx add " + name +
             ":libabc@1.0.0`. "
             "Use `cx index yank libabc@1.0.0 --owner team --reason 'reason' --index-dir .` to "
             "withdraw a release.\n"}};
    Json files = Json::array();
    for (auto &[n, _] : contents) {
        if (fs::exists(root / n) || fs::is_symlink(root / n)) {
            if (n == "README.md" || n == ".gitignore" || n == ".gitattributes")
                continue;
            fail("registry", "refusing to overwrite existing registry file " + n);
        }
        files.push_back(n);
    }
    if (!o.dry) {
        // A newly created directory is an independent registry. For an existing
        // subdirectory, let Git enforce its own ceiling and worktree discovery.
        bool fresh = fs::create_directories(root);
        bool initialized = fs::exists(root / ".git");
        if (!initialized && !fresh) {
            auto probe = run_process(tool("git"), {"rev-parse", "--is-inside-work-tree"}, root);
            initialized = !probe.status && trim(probe.out) == "true";
        }
        if (!initialized) {
            auto res = run_process(
                tool("git"), {"init", "--quiet", "--template=", "--initial-branch=main"}, root);
            if (res.status)
                fail("git", "cannot initialize registry: " + res.err);
        }
        for (auto &n : files)
            write(root / path(n.get<string>()), contents.at(n.get<string>()));
    }
    report["directory"] = u8(root);
    report["name"] = name;
    report["files"] = files;
    report["changed"] = true;
}
} // namespace
void verify_registry(const Registry &reg, const Path &root, const Options &o, Json &report) {
    report["provider"] = reg.format;
    size_t total = 0;
    if (reg.format == "cx-index") {
        auto doc = native_index(reg.directory);
        std::set<string> snapshots;
        std::function<void(const Json &)> verify_captured = [&](auto &release) {
            for (auto &[key, dep] : release.at("dependencies").items()) {
                if (!dep.contains("vendor"))
                    continue;
                auto &vendor = dep.at("vendor");
                string sha = vendor.at("source").at("sha256");
                if (snapshots.insert(sha).second) {
                    auto dir = git_package_source(reg, root, o, vendor).directory;
                    if (source_digest(dir) != sha)
                        fail("integrity", "vendored source mismatch for " + key);
                }
                verify_captured(vendor);
            }
        };
        for (auto &[name, p] : doc.at("packages").items())
            for (auto &v : p.at("versions")) {
                auto project = git_package_source(reg, root, o, v);
                auto src = git_release(project.directory, name, v.at("version"));
                if (src.at("source").at("sha256") != v.at("source").at("sha256") ||
                    src.at("exports") != v.at("exports"))
                    fail("integrity", "registry source or exports disagree for " + name + "@" +
                                          v.at("version").get<string>());
                verify_captured(v);
                ++total;
            }
        report["snapshots"] = snapshots.size();
        report["packages"] = doc.at("packages").size();
        report["indexId"] = hash(doc.dump());
    } else if (reg.format == "cx") {
        auto rel = git_release(reg.directory);
        report["packages"] = 1;
        report["release"] = rel;
        total = 1;
    } else
        fail("registry",
             "check validates CX registry projects, use search or info for " + reg.format);
    report["releases"] = total;
}
namespace {
// Compare every locked selection with the chosen index. Never rewrite a
// consumer's lock, even for a withdrawn or no longer available version.
int registry_audit(const Options &o, Json &report) {
    Project p(fs::current_path());
    const auto file = p.root / "cx.lock";
    if (fs::is_symlink(file) || !fs::is_regular_file(file) ||
        fs::file_size(file) > 64 * 1024 * 1024)
        fail("lock", "expected a regular cx.lock");
    auto doc = Json::parse(read(file), nullptr, false);
    if (!doc.is_object() || doc.value("format", 0) != 1 || !doc.contains("requests") ||
        !doc.at("requests").is_object())
        fail("lock", "unsupported cx.lock");
    std::map<string, Registry> opened;
    std::map<string, Json> results;
    Json rows = Json::array();
    unsigned alerts = 0, unavailable = 0;
    auto query = o;
    query.dry = true;
    for (auto &[selection, entry] : doc.at("requests").items())
        for (auto &[id, node] : entry.at("packages").items()) {
            auto &binding = node.at("registry");
            if (!binding.is_object())
                continue;
            const auto &release = binding.at("release");
            auto index = binding.at("index").get<string>();
            auto name = node.at("config").at("name").get<string>();
            auto version = release.at("version").get<string>();
            if (!o.arg.empty() && o.arg != id && o.arg != name &&
                canonical_registry(o.arg) != index &&
                (!binding.contains("upstream") ||
                 binding.at("upstream").value("alias", "") != o.arg))
                continue;
            auto sha = release.at("source").at("sha256").get<string>();
            auto key = hash(binding.dump());
            if (!results.contains(key)) {
                Json item = {{"registry", index},
                             {"name", name},
                             {"version", version},
                             {"sourceSha256", sha},
                             {"status", "active"}};
                try {
                    if (sha.size() != 64 ||
                        sha.find_first_not_of("abcdef0123456789") != string::npos)
                        fail("integrity", "invalid locked digest");
                    auto cache = local(p.root, ".cx/store/" + sha, "store");
                    bool cached = fs::is_directory(cache);
                    item["cached"] = cached;
                    if (cached && source_digest(cache) != sha)
                        fail("integrity", "cached source was modified");
                    if (binding.contains("vendorId")) {
                        item["status"] = cached ? "cache-verified" : "unavailable";
                        item["reason"] =
                            "embedded source, check the parent release for withdrawals";
                    } else if (index == "git") {
                        item["status"] = cached ? "cache-verified" : "unavailable";
                        item["reason"] = "direct Git pin, no registry withdrawal list";
                        item["commit"] = binding.at("upstream").at("provenance").at("commit");
                    } else {
                        if (!opened.contains(index))
                            opened[index] = open_registry(&p, query, index);
                        const auto &reg = opened.at(index);
                        item["provenance"] = reg.provenance;
                        auto coord = coordinate(index + ":" + name + "@" + version);
                        auto target = id.starts_with("host:")
                                          ? host()
                                          : machine(selection.substr(0, selection.find('/')));
                        Json settings = Json::object();
                        if (reg.format == "conda-forge" && binding.contains("upstream")) {
                            auto &old = binding.at("upstream");
                            settings = old.at("adapter");
                            auto request = coordinate(old.at("request").get<string>());
                            if (request.version.contains('#'))
                                coord.version = request.version;
                        }
                        auto current = upstream_package(reg, coord.name, coord.version, false,
                                                        target, settings);
                        auto &pkg = current.at("package");
                        if (reg.format == "homebrew" && binding.contains("upstream") &&
                            pkg.at("source").is_object() && !pkg.value("yanked", false))
                            select_bottle(pkg, binding.at("upstream").at("adapter"));
                        if (reg.format == "conan" && binding.contains("upstream") &&
                            binding.at("upstream").contains("revision")) {
                            item["lockedRevision"] = binding.at("upstream").at("revision");
                            item["currentRevision"] = pkg.value("revision", "");
                            if (item["lockedRevision"] != item["currentRevision"]) {
                                item["status"] = "changed";
                                item["reason"] =
                                    "a different Conan recipe revision is now selected";
                            }
                        }
                        if (pkg.value("yanked", false)) {
                            item["status"] = "withdrawn";
                            item["reason"] =
                                current.value("release", Json::object())
                                    .value("withdrawalReason",
                                           current.value("yanked_versions", Json::object())
                                               .value(version, "withdrawn by upstream"));
                        } else if (current.contains("release")) {
                            auto &source = current.at("release").at("source");
                            if (source.at("sha256") != sha ||
                                source.value("commit", "") !=
                                    release.at("source").value("commit", ""))
                                item["status"] = "changed";
                        } else if (binding.contains("upstream")) {
                            const auto &was = binding.at("upstream").at("source");
                            if (!pkg.at("source").is_object()) {
                                item["status"] = "unavailable";
                                item["reason"] =
                                    current.value("recipeWarning", "incomplete source metadata");
                            } else if (pkg.at("source").value("integrity", "") !=
                                           was.value("integrity", "") ||
                                       pkg.at("source").value("recipeSha256", "") !=
                                           was.value("recipeSha256", ""))
                                item["status"] = "changed";
                        }
                    }
                } catch (const internal::Failure &e) {
                    item["status"] = e.code == "integrity" ? "changed"
                                     : e.code == "missing" ? "missing"
                                                           : "unavailable";
                    item["reason"] = e.what();
                }
                results[key] = std::move(item);
            }
            auto item = results.at(key);
            item["selection"] = selection;
            item["id"] = id;
            auto status = item.at("status").get<string>();
            if (status == "unavailable")
                unavailable++;
            else if (status != "active" && status != "cache-verified")
                alerts++;
            rows.push_back(std::move(item));
        }
    if (rows.empty() && !o.arg.empty())
        fail("registry", "no matching entry in cx.lock");
    report["checks"] = rows;
    report["alerts"] = alerts;
    report["unavailable"] = unavailable;
    report["offline"] = o.offline;
    report["lockSha256"] = file_hash(file);
    report["status"] = alerts ? "attention" : unavailable ? "incomplete" : "passed";
    if (o.json)
        std::cout << report.dump(2) << "\n";
    else {
        for (auto &item : rows)
            std::cout << item.at("status").get<string>() << "  " << item.at("id").get<string>() << "@"
                 << item.at("version").get<string>() << "  " << item.at("selection").get<string>()
                 << "  " << item.value("reason", "") << "\n";
        std::cout << rows.size() << " locked entries, " << alerts << " alerts, " << unavailable
             << " unavailable\n";
    }
    return alerts ? 1 : unavailable ? 2 : 0;
}
} // namespace
int registry_command(const Options &o) {
    const auto &action = o.action;
    Json report = {{"format", "cx-registry-result/1"},
                   {"schema", 1},
                   {"command", "registry"},
                   {"action", action},
                   {"dryRun", o.dry},
                   {"status", "passed"}};
    // Report how a Git snapshot was accessed. This is execution detail,
    // separate from the provenance used in the lock.
    auto index_view = [&](const Registry &registry) {
        if (registry.documents)
            report["indexes"][registry.name] = {{"mode", "archive"},
                                                {"documents", registry.documents->size()}};
        else if (registry.provenance.value("transport", "") == "git")
            report["indexes"][registry.name] = {{"mode", "directory"}};
    };
    auto sync_catalog = [&](const Registry &reg) {
        auto target = o.target.empty() ? host() : machine(o.target);
        auto listing = catalog_listing(reg, "", target);
        if (!listing.is_array() || listing.empty())
            fail("registry", "no packages in " + reg.name);
        auto &view = report["indexes"][reg.name];
        if (!view.contains("mode"))
            view["mode"] = reg.directory.empty() ? "https" : "directory";
        view["packages"] = listing.size();
        view["target"] = target.id;
        view["offline"] = o.offline;
    };
    if (action == "audit")
        return registry_audit(o, report);
    if (action == "init")
        initialize(o, report);
    else if (action == "check" || action == "link") {
        auto root = project_root(o);
        if (!fs::is_directory(root))
            fail("registry", "no registry directory " + u8(root));
        root = fs::canonical(root);
        if (action == "check") {
            auto type = detect_registry(root, "auto");
            verify_registry(Registry{"local", type, root}, root, o, report);
        } else {
            if (o.owner.empty())
                fail("registry", "registry link requires --owner");
            auto spec = specification(o, o.git_url.empty() ? o.arg : o.git_url);
            auto loc = spec.at("git").get<string>();
            if (!loc.contains("://"))
                spec["git"] = u8(fs::absolute(path(loc)).lexically_normal());
            auto repo = git_snapshot(root, o, "git", spec);
            auto value = git_release(repo.directory, o.git_url.empty() ? "" : o.arg);
            auto &s = value.at("source");
            for (auto field : {"git", "ref", "commit", "path"})
                s[field] = repo.provenance.at(field);
            std::unique_ptr<Lock> guard;
            if (!o.dry) {
                auto dir = local(root, ".cx", "registry lock");
                fs::create_directories(dir);
                guard = std::make_unique<Lock>(dir / "registry.lock");
            }
            link_index(o, root, value, value.at("name"), report);
        }
    } else {
        Project p(fs::current_path());
        auto specs = registry_specs(p);
        if (action == "list") {
            report["builtin"] = builtin_registries();
            report["aliases"] = {{"linuxbrew", "homebrew"},
                                 {"brew", "homebrew"},
                                 {"chocolatey", "choco"},
                                 {"conda", "conda-forge"}};
            report["registries"] = specs;
        } else if (action == "sync") {
            auto selector = canonical_registry(o.arg);
            if (!selector.empty() && !specs.contains(selector) && !package_registry(selector))
                fail("registry", "unknown registry " + o.arg);
            report["registries"] = Json::object();
            if (package_registry(selector))
                specs[selector] = Json::object();
            for (auto &[k, _] : specs.items()) {
                if (!selector.empty() && selector != k)
                    continue;
                auto reg = open_registry(&p, o, k);
                index_view(reg);
                if (reg.format == "catalog")
                    report["indexes"][k] = {{"mode", "catalog"},
                        {"snapshotId", reg.provenance.value("snapshotId", string{})},
                        {"records", reg.provenance.value("recordCount", std::size_t{})},
                        {"coverage", reg.provenance.value("coverage", Json::object())}};
                else if (package_registry(reg.format))
                    sync_catalog(reg);
                else if (reg.provenance.contains("url"))
                    check_conan_remote(reg);
                report["registries"][k] = reg.provenance;
            }
        } else {
            check_alias(o.arg);
            bool remove = action == "remove";
            if (remove != specs.contains(o.arg))
                fail("registry", remove ? "no such registry: " + o.arg
                                        : "registry is already declared: " + o.arg);
            auto file = p.root / "cx.toml";
            if (fs::is_symlink(file))
                fail("registry", "refusing to change symlinked manifest");
            if (remove)
                for (auto &f : manifest_files(p.root))
                    if (parse_toml(read(f), u8(f))
                            .value("registries", Json::object())
                            .contains(o.arg))
                        file = f;
            if (fs::is_symlink(file) || !fs::is_regular_file(file))
                fail("registry", "expected regular manifest");
            auto before = read(file);
            Json value = nullptr;
            if (!remove) {
                value = specification(o, o.git_url);
                Registry reg;
                if (value.value("format", string{}) == "catalog") {
                    auto location = fs::absolute(path(value.at("path").get<string>())).lexically_normal();
                    const auto relative = location.lexically_relative(p.root);
                    value["path"] = u8(relative.empty() ? location : relative);
                    reg = local_catalog_registry(&p, o, o.arg, value);
                } else if (value.contains("url")) {
                    if (value.at("format") == "conan-v2") {
                        reg = conan_registry(o.arg, value, o);
                        check_conan_remote(reg);
                    } else
                        reg = catalog_registry(&p, o, o.arg, value);
                } else {
                    auto loc = value.at("git").get<string>();
                    if (!loc.contains("://") && !path(loc).is_absolute())
                        value["git"] = u8(
                            fs::absolute(path(loc)).lexically_normal().lexically_relative(p.root));
                    reg = git_snapshot(p.root, o, o.arg, value);
                    if (reg.format == "conan" && conan_listing(reg, "").empty())
                        fail("registry", "no Conan config.yml records in Git index");
                }
                if (reg.format == "cx-index")
                    native_index(reg.directory);
                if (reg.format == "cx")
                    git_release(reg.directory);
                index_view(reg);
                if (package_registry(reg.format))
                    sync_catalog(reg);
                report["source"] = reg.provenance;
            }
            auto next = edit_toml(before, "registries", o.arg, value);
            auto raw = parse_toml(next, u8(file));
            if (file == p.root / "cx.toml" && manifest_files(p.root).size() == 1)
                check_manifest(raw, file, p.multi);
            if (!o.dry) {
                if (read(file) != before)
                    fail("stale", "manifest changed during registry validation");
                write(file, next);
            } else
                report["toml"] = next;
            report["name"] = o.arg;
            report["changed"] = before != next;
        }
    }
    if (o.json)
        std::cout << report.dump(2) << "\n";
    else {
        std::cout << "Registry " << action << "  "
             << report.value("name", report.value("package", report.value("directory", "")))
             << (o.dry ? "  (preview)" : "") << "\n";
        if (report.contains("releases"))
            std::cout << report.at("packages").dump() << " packages, " << report.at("releases").dump()
                 << " verified releases\n";
        if (report.contains("source"))
            std::cout << "  "
                 << report.at("source").value("commit", report.at("source").value("url", ""))
                 << (report.at("source").value("transport", "") == "catalog"
                         ? report.at("source").value("path", "") : "")
                 << "\n";
        if (report.contains("builtin"))
            std::cout << "Built-in  " << join(builtin_registries(), ", ") << "\n";
        if (report.contains("registries"))
            for (auto &[n, s] : report.at("registries").items())
                std::cout << "  " << n << "  " << s.value("git", s.value("url", s.value("path", ""))) << "  "
                     << (s.contains("url")
                             ? (s.value("format", "").starts_with("conan")
                                    ? s.value("user", "_") + "/" + s.value("channel", "_")
                                    : s.value("format", ""))
                             : s.value("commit", s.value("ref", "HEAD")))
                     << "\n";
    }
    return 0;
}
} // namespace cx
