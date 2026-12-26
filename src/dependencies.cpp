#include "manifest.hpp"
#include <iostream>
#include "project_selection.hpp"
#include "upstream.hpp"
#include "package_registry.hpp"
#include "output.hpp"
#include "snapshot.hpp"
#include "sdk.hpp"
#include <algorithm>
#include <optional>
#include <regex>

namespace cx {
namespace {
Path store_path(const Path &root, const string &id) {
    static const std::regex digest("^[0-9a-f]{64}$");
    if (!std::regex_match(id, digest))
        fail("integrity", "malformed source digest");
    return local(root, ".cx/store/" + id, "source cache");
}

string check_id(const string &id) {
    static const std::regex valid("^[a-z][a-zA-Z0-9_-]{0,62}$");
    if (!std::regex_match(id, valid))
        fail("dependency", "invalid package or checkout name " + id);
    return id;
}
} // namespace

Path native_snapshot(const Options &o, bool requested) {
    if (o.index_dir.empty() || o.command == "publish" || o.command == "index")
        return {};
    auto root = fs::absolute(path(o.index_dir)).lexically_normal();
    if (fs::is_directory(root / "cx-index"))
        return local(root, "cx-index", "registry snapshot");
    if (requested || fs::is_regular_file(root / "cx-registry.toml"))
        return root;
    // --index-dir is shared with other registries. Do not reinterpret a
    // different provider's index.json (e.g. a recipe catalog) as cx-index.
    if (fs::is_regular_file(root / "index.json")) {
        auto file = local(root, "index.json", "cx-index");
        if (fs::file_size(file) <= 32 * 1024 * 1024) {
            auto doc = Json::parse(read(file), nullptr, false);
            if (doc.is_object() && doc.contains("format") && doc.at("format") == "cx-index/1")
                return root;
        }
    }
    return {};
}

Path native_source(const Path &root, const Json &release, bool offline) {
    return native_source(root, release, offline, {});
}

Path native_source(const Path &root, const Json &release, bool offline, const Path &snapshot) {
    const auto &source = release.at("source");
    string expected = source.at("sha256");
    auto cached = store_path(root, expected);
    if (fs::exists(cached)) {
        if (source_digest(cached) != expected)
            fail("integrity",
                 "damaged package cache " + u8(cached) +
                     ". Move this damaged cache entry aside before fetching it again.");
        return cached;
    }
    auto project = check_id(source.at("project"));
    Path base;
    if (!snapshot.empty())
        base = local(snapshot, "sources", "cx-index sources");
    else if (!env("CX_SOURCE_ROOT").empty())
        base = path(env("CX_SOURCE_ROOT"));
    else if (!env("CX_INDEX").empty())
        base = path(env("CX_INDEX")) / "sources";
    else {
        auto home = this_exe().parent_path().parent_path();
        auto packaged = home / "cx-index/sources";
        base = fs::is_directory(packaged / path(project)) ? packaged : home / "examples";
    }
    if (!base.is_absolute())
        fail("source", "CX_SOURCE_ROOT must be an absolute directory");
    auto checkout = local(base, project, "cx-index project");
    string dir = source.at("path");
    auto location = dir == "." ? checkout : local(checkout, dir, "cx-index package");
    if (!fs::is_directory(location))
        fail("source",
             string(offline ? "offline: " : "") + "missing checkout " + u8(location) +
                 " or cached source " + expected +
                 (snapshot.empty()
                      ? ". Set CX_SOURCE_ROOT to the directory containing " + project + "."
                      : ". Provide the matching sources/ in the selected snapshot."));
    if (source_digest(location) != expected)
        fail("integrity", "source digest mismatch in " + u8(location));
    return location;
}

void cache_sources(const Plan &plan) {
    std::set<string> copied;
    for (const auto &[id, n] : plan.nodes) {
        if (n.registry.is_null())
            continue;
        string digest = n.registry.at("release").at("source").at("sha256");
        if (!copied.insert(digest).second)
            continue;
        auto dst = store_path(plan.root, digest);
        if (fs::exists(dst)) {
            if (source_digest(dst) != digest)
                fail("integrity", "damaged cache for " + id);
            continue;
        }
        fs::create_directories(dst.parent_path());
        auto stage = dst.parent_path() / ("incoming-" + nonce());
        try {
            fs::create_directory(stage);
            for (const auto &f : fs::directory_iterator(n.dir)) {
                string s = u8(f.path().filename());
                if (package_metadata(s))
                    fs::copy_file(f.path(), stage / f.path().filename());
            }
            fs::copy(n.dir / "src", stage / "src",
                     fs::copy_options::recursive | fs::copy_options::skip_symlinks);
            if (source_digest(stage) != digest)
                fail("integrity", "source changed while copying " + id);
            fs::rename(stage, dst);
        } catch (...) {
            std::error_code ignored;
            fs::remove_all(stage, ignored);
            throw;
        }
        std::cerr << "  Cached  " << id << "  sha256:" << digest.substr(0, 16) << "\n";
    }
}

void export_bundle(const Plan &plan, const Options &opt) {
    if (opt.out.empty())
        return;
    auto out = fs::absolute(path(opt.out));
    if (fs::is_symlink(out) || fs::exists(out))
        fail("bundle", "--out needs a new directory");
    if (inside(plan.root / ".cx/store", out))
        fail("bundle", "bundle destination overlaps the source cache");
    fs::create_directories(out.parent_path());
    auto stage = out.parent_path() / (".cx-export-" + nonce());
    if (!fs::create_directory(stage))
        fail("bundle", "cannot reserve temporary output");
    try {
        auto lock = Json::parse(read(plan.root / "cx.lock"));
        const bool dev = std::any_of(plan.nodes.begin(), plan.nodes.end(),
                                     [](auto &n) { return !n.second.dev_deps.empty(); });
        auto key = request_key(plan.target, plan.roots, opt) + (dev ? "/dev" : "");
        Json scoped = {{"format", 1}, {"requests", {{key, lock.at("requests").at(key)}}}};
        Json sources = Json::object();
        fs::create_directories(stage / "store");
        for (auto &[id, n] : plan.nodes) {
            if (n.registry.is_null())
                continue;
            auto digest = n.registry.at("release").at("source").at("sha256").get<string>();
            sources[id] = digest;
            auto target = stage / "store" / digest;
            if (fs::exists(target))
                continue;
            auto source = store_path(plan.root, digest);
            if (source_digest(source) != digest)
                fail("integrity", "source cache changed while bundling " + id);
            fs::copy(source, target, fs::copy_options::recursive | fs::copy_options::skip_symlinks);
            if (source_digest(target) != digest)
                fail("integrity", "copied source changed for " + id);
        }
        auto bytes = scoped.dump(2) + "\n";
        write(stage / "cx.lock", bytes);
        Json manifest = {{"format", "cx-offline/1"},
                         {"sources", sources},
                         {"lockSha256", hash(bytes)},
                         {"request", key}};
        if (opt.with_sdk)
            manifest["tools"] = export_sdk_files(stage, plan.target.id);
        auto summary = manifest.dump(2) + "\n";
        write(stage / "bundle.json", summary);
        fs::rename(stage, out);
        if (!opt.json)
            std::cout << u8(out) << "  " << sources.size() << " verified dependencies\nbundle.json  "
                 << hash(summary) << "\n";
    } catch (...) {
        std::error_code ec;
        fs::remove_all(stage, ec);
        throw;
    }
}
Json import_bundle(const Path &root, const Options &opt) {
    auto dir = fs::canonical(path(opt.source));
    auto inventory = read(local(dir, "bundle.json", "offline bundle"));
    if (!opt.expected.empty() && hash(inventory) != opt.expected)
        fail("integrity", "unexpected bundle.json SHA-256");
    auto manifest = Json::parse(inventory);
    auto bytes = read(local(dir, "cx.lock", "offline bundle"));
    if (manifest.at("format") != "cx-offline/1" || manifest.at("lockSha256") != hash(bytes))
        fail("integrity", "bad offline bundle format or lock digest");
    auto lock = Json::parse(bytes);
    auto key = manifest.at("request").get<string>();
    if (lock.at("format") != 1 || lock.at("requests").size() != 1)
        fail("bundle", "invalid bundle lock");
    auto &selection = lock.at("requests").at(key);
    auto file = root / "cx.lock";
    if (fs::is_symlink(file))
        fail("bundle", "symlinked lock file");
    if (!fs::is_regular_file(file))
        fail("bundle",
             "restore your project cx.lock first, or review and copy the exported cx.lock");
    auto project_lock = Json::parse(read(file));
    if (!project_lock.at("requests").contains(key) ||
        project_lock.at("requests").at(key) != selection)
        fail("bundle", "bundle selection differs from the committed project lock");
    Json sources = Json::object();
    std::map<Path, Path> copies;
    for (auto &[id, n] : selection.at("packages").items()) {
        if (n.at("registry").is_null())
            continue;
        string digest = n.at("registry").at("release").at("source").at("sha256");
        auto dest = store_path(root, digest);
        auto from = local(dir, "store/" + digest, "bundle source");
        sources[id] = digest;
        if (!fs::is_directory(from))
            fail("bundle", "missing " + id + " sha256:" + digest);
        if (source_digest(from) != digest)
            fail("integrity", "offline package digest mismatch for " + id);
        if (fs::exists(dest)) {
            if (source_digest(dest) != digest)
                fail("integrity", "damaged local source cache for " + id);
        } else
            copies.emplace(dest, from);
    }
    if (sources != manifest.at("sources"))
        fail("bundle", "source table differs from verified project lock");
    if (opt.install_sdk) {
        if (!manifest.contains("tools") || opt.expected.empty())
            fail("bundle", "use a trusted bundle exported with --with-sdk and provide its digest");
        auto target = key.substr(0, key.find('/'));
        if (!opt.target.empty() && opt.target != target)
            fail("bundle", "bundle target does not match --target");
        if (!opt.selector.empty() && selection.at("roots") != Json::array({opt.selector}))
            fail("bundle", "bundle package does not match -p");
        install_sdk_files(dir, manifest.at("tools"), selection, target);
    }
    for (auto &[dest, from] : copies) {
        fs::create_directories(dest.parent_path());
        auto stage = dest.parent_path() / ("incoming-" + nonce());
        try {
            fs::create_directory(stage);
            for (auto &item : fs::directory_iterator(from)) {
                auto file = u8(item.path().filename());
                if (package_metadata(file))
                    fs::copy_file(item.path(), stage / path(file));
            }
            fs::copy(from / "src", stage / "src",
                     fs::copy_options::recursive | fs::copy_options::skip_symlinks);
            if (source_digest(stage) != u8(dest.filename()))
                fail("integrity", "offline source changed during import");
            fs::rename(stage, dest);
        } catch (...) {
            std::error_code ec;
            fs::remove_all(stage, ec);
            throw;
        }
    }
    std::cerr << "Restored  " << copies.size() << " sources from " << u8(dir) << "\n";
    return manifest;
}

int edit_dependency(const Options &options) { return edit_dependency(options, {}); }
int edit_dependency(const Options &options, const Path &manifest_directory) {
    auto opt = options;
    Project p(manifest_directory.empty() ? fs::current_path() : manifest_directory);
    opt.registry_base = p.root;
    string arg = opt.arg, origin, name, req;
    Json direct = nullptr;
    if (opt.command == "add" && arg.contains(':') && arg.contains('/') && !arg.contains('@') &&
        !arg.contains("://")) {
        auto prefix = arg.substr(0, arg.find(':'));
        auto spec = registry_specs(p).value(prefix, Json::object());
        auto format = spec.value("format", "");
        if (prefix == "conan" || format == "conan" || format == "conan-v2") {
            arg[arg.find('/')] = '@';
            opt.arg = arg;
        }
    }
    if (opt.command == "add" &&
        (!opt.git_url.empty() || arg.contains("://") || arg.starts_with("./") ||
         arg.starts_with("../") || path(arg).is_absolute() || arg.ends_with(".git"))) {
        direct = git_dependency(p, opt, name);
    } else {
        if (!opt.git_ref.empty() || !opt.git_path.empty())
            fail("arguments", "--ref and --path need a Git dependency");
        if (arg.starts_with("cx-index:") && opt.dependency_alias.empty() && !opt.direct &&
            opt.index_dir.empty())
            arg.erase(0, 9);
        if (arg.contains(':')) {
            auto c = coordinate(arg);
            arg = opt.arg = c.str();
            if (!opt.direct && opt.dependency_alias.empty() && opt.index_dir.empty() &&
                opt.archive.empty() &&
                (c.registry == "bcr" || c.registry == "vcpkg" || c.registry == "xmake" ||
                 c.registry == "conan" || package_registry(c.registry))) {
                try {
                    auto choice = origin_binding(native_index({}), arg);
                    arg = choice.at("package").get<string>() + "@" +
                          choice.at("version").get<string>();
                    origin = choice.at("origin");
                } catch (const internal::Failure &e) {
                    if (e.code != "binding" && e.code != "index")
                        throw;
                }
            }
            if (origin.empty()) {
                name = opt.dependency_alias.empty() ? c.name : opt.dependency_alias;
                if (opt.dependency_alias.empty()) {
                    // Preserve the upstream identity while deriving a valid local TOML key.
                    for (auto &ch : name)
                        if (ch == '.' || ch == '+' || ch == '@')
                            ch = '_';
                    if (!name.empty() && name[0] >= 'A' && name[0] <= 'Z')
                        name[0] += 'a' - 'A';
                    if (!name.empty() && (name[0] < 'a' || name[0] > 'z'))
                        name = "pkg_" + name;
                    if (name.size() > 63)
                        name = name.substr(0, 54) + "_" + hash(c.name).substr(0, 8);
                }
                direct = c.str();
            }
        }
        if (direct.is_null()) {
            if (opt.direct || !opt.dependency_alias.empty() || !opt.archive.empty())
                fail("arguments", "--direct, --archive and --as require an upstream dependency");
            auto pos = arg.find('@');
            name = arg.substr(0, pos);
            req = pos == string::npos ? "" : arg.substr(pos + 1);
        }
    }
    check_id(name);
    if (opt.command == "add" && direct.is_string() && upstream_locator(direct)) {
        const auto selected = coordinate(direct.get<string>());
        const auto spec = registry_specs(p).value(selected.registry, Json::object());
        if (spec.value("format", string{}) == "catalog" && selected.version.empty())
            fail("catalog_exact_version", "catalog dependencies require an exact observed version: " + selected.str());
    }
    auto alias = opt.selector.empty() ? p.current : opt.selector;
    if (!p.dirs.contains(alias))
        fail("member", "unknown member " + alias);
    auto dir = p.dirs.at(alias);
    string role = opt.dev_dependencies     ? "dev-dependencies"
                  : opt.private_dependency ? "private-dependencies"
                                           : "dependencies";
    auto cache = local(p.root, ".cx", "cache");
    std::unique_ptr<Lock> guard;
    if (!opt.dry) {
        fs::create_directories(cache);
        guard = std::make_unique<Lock>(cache / "build.lock");
    }
    auto declared = read_manifest(dir);
    struct Part {
        string original, edited;
        Json doc;
    };
    const auto files = manifest_files(dir);
    std::map<Path, Part> parts;
    for (const auto &file : files) {
        if (fs::is_symlink(file) || !fs::is_regular_file(file) ||
            fs::file_size(file) > 32 * 1024 * 1024)
            fail("dependency", "expected an ordinary manifest " + u8(file));
        auto original = read(file);
        parts.emplace(file, Part{original, original, parse_toml(original, u8(file))});
    }

    // Removal follows the exact author. Adding prefers an existing single
    // section, including an empty table. Avoid guessing between fragments.
    auto owner = [&](const string &section, bool remove, const Path &fallback) {
        std::vector<Path> candidates;
        for (auto &file : files) {
            auto &doc = parts.at(file).doc;
            if (doc.contains(section) && (!remove || doc.at(section).contains(name)))
                candidates.push_back(file);
        }
        if (remove && candidates.size() != 1)
            fail("dependency", "expected one declaration of " + name + " in [" + section + "]");
        return candidates.size() == 1 ? candidates.front() : fallback;
    };
    auto edit = [&](const string &section, const Json &value, const Path &fallback) {
        Path file = owner(section, value.is_null(), fallback);
        auto &part = parts.at(file);
        if (part.original.starts_with("# Managed by cx pin."))
            fail("dependency", "refusing to modify managed fragment " + u8(file));
        part.edited = edit_toml(part.edited, section, name, value);
        return file;
    };
    auto change = [&](bool remove) {
        auto matches = [&](const Path &file, const string &expected) {
            return !fs::is_symlink(file) && fs::is_regular_file(file) &&
                   fs::file_size(file) == expected.size() && read(file) == expected;
        };
        auto verify = [&](bool after) {
            if (manifest_files(dir) != files)
                fail("stale", "manifest fragments changed during dependency resolution");
            for (const auto &[file, part] : parts)
                if (!matches(file, after ? part.edited : part.original))
                    fail("stale", u8(file) + " changed during dependency resolution");
        };
        verify(false);
        auto settings = opt;
        settings.dev_dependencies = role == "dev-dependencies";
        bool packages_only =
            !settings.target.empty() && !target_installed(machine(settings.target).id);
        auto emit = [&](const Plan &plan) {
            Json rows = Json::array();
            for (auto &[file, part] : parts)
                if (part.edited != part.original) {
                    Json row = {{"path", u8(file.lexically_relative(p.root))},
                                {"beforeSha256", hash(part.original)},
                                {"afterSha256", hash(part.edited)}};
                    if (opt.dry)
                        row["toml"] = part.edited;
                    rows.push_back(std::move(row));
                }
            Json resolved = Json::object();
            for (auto &[key, n] : plan.nodes)
                resolved[key] = n.cfg.at("version");
            Json info = {{"format", "cx-dependency-edit/1"},
                         {"schema", 1},
                         {"command", opt.command},
                         {"package", alias},
                         {"dependency", name},
                         {"constraint", remove ? declared.at(role).at(name)
                                               : (direct.is_null() ? Json(req) : direct)},
                         {"role", role},
                         {"dryRun", opt.dry},
                         {"applied", !opt.dry},
                         {"changes", rows},
                         {"resolved", resolved}};
            info["packageOnly"] = packages_only;
            if (!origin.empty())
                info["origin"] = origin;
            for (auto &[id, node] : plan.nodes)
                if (node.registry.is_object() && node.registry.contains("upstream"))
                    info["upstream"][id] = node.registry.at("upstream");
            if (remove && declared.contains("origins") && declared.at("origins").contains(name))
                info["origin"] = declared.at("origins").at(name);
            if (!opt.dry)
                info["lockSha256"] = file_hash(p.root / "cx.lock");
            std::cout << json_text(info);
        };
        if (opt.dry && opt.json) {
            Temp tmp;
            auto fileset = snapshot(p.root);
            for (auto &[file, part] : parts)
                fileset[u8(file.lexically_relative(p.root))] = part.edited;
            stage(fileset, tmp.dir);
            stage_packages(p.root / ".cx/store", tmp.dir);
            Project after(tmp.dir);
            settings.selector = alias;
            auto plan = plans(after, settings).at(0);
            if (!plan.issues.empty())
                fail("blocked", join(plan.issues, "\n"));
            verify(false);
            emit(plan);
            return;
        }
        if (opt.dry) {
            for (auto &file : files) {
                auto &part = parts.at(file);
                if (part.edited == part.original)
                    continue;
                if (files.size() > 1)
                    std::cout << "# " << u8(file.filename()) << "\n";
                std::cout << part.edited;
                if (!part.edited.ends_with('\n'))
                    std::cout << "\n";
            }
            return;
        }
        auto before = p.root / "cx.lock";
        bool had_lock = fs::exists(before);
        if (fs::is_symlink(before) || (had_lock && !fs::is_regular_file(before)))
            fail("lock", "cx.lock must be a local regular file");
        auto saved = had_lock ? read(before) : "";
        std::vector<Path> touched;
        try {
            for (auto &file : files) {
                auto &part = parts.at(file);
                if (part.original == part.edited)
                    continue;
                if (!matches(file, part.original))
                    fail("stale", u8(file) + " changed during dependency resolution");
                touched.push_back(file);
                write(file, part.edited);
            }
            Project after(dir);
            auto plan = plans(after, settings).at(0);
            if (!plan.issues.empty())
                fail("blocked", join(plan.issues, "\n"));
            if (!remove)
                cache_sources(plan);
            std::optional<Compiler> compiler;
            if (!packages_only)
                compiler = compiler_for(plan, settings);
            verify(true);
            if (fs::is_symlink(before) || fs::exists(before) != had_lock ||
                (had_lock && !matches(before, saved)))
                fail("stale", "lock changed during dependency resolution");
            if (compiler)
                update_lock(plan, *compiler, settings);
            else
                update_package_lock(plan, settings);
            if (opt.json)
                emit(plan);
            else if (!remove) {
                for (auto &[id, node] : plan.nodes) {
                    if (!imported_source(node))
                        continue;
                    const auto &up = node.registry.at("upstream");
                    if (!up.contains("build"))
                        continue;
                    const auto &build = up.at("build");
                    if (build.contains("skippedCMake"))
                        std::cerr << "  Headers  " << id << "  CMake skipped ("
                             << build.at("skippedCMake").at("code").get<string>()
                             << "). Set [adapters." << up.at("alias").get<string>()
                             << ".cmake] to require target translation.\n";
                    else if (build.at("frontend") == "cmake")
                        std::cerr << "  Imported  " << id << "  CMake "
                             << build.at("target").get<string>() << " ("
                             << build.at("interface").at("sources").size() << " sources)\n";
                }
            }
        } catch (...) {
            // Only restore our own bytes. A concurrent editor owns its changes.
            for (auto it = touched.rbegin(); it != touched.rend(); ++it) {
                try {
                    auto &part = parts.at(*it);
                    if (matches(*it, part.edited))
                        write(*it, part.original);
                } catch (const std::exception &err) {
                    std::cerr << "cx[rollback] " << u8(*it) << ": " << err.what() << "\n";
                }
            }
            throw;
        }
    };
    Strings matches;
    for (auto field : {"dependencies", "dev-dependencies", "private-dependencies"})
        if (declared.contains(field) && declared.at(field).contains(name))
            matches.push_back(field);
    if (opt.command == "remove") {
        if (matches.size() != 1)
            fail("dependency",
                 "expected one unconditional declaration of " + name + " in the package manifests");
        role = matches.front();
        auto file = edit(role, nullptr, dir / "cx.toml");
        if (declared.contains("origins") && declared.at("origins").contains(name))
            edit("origins", nullptr, file);
        change(true);
        if (!opt.dry && !opt.json)
            std::cout << "Removed " << name << "\n";
        return 0;
    }
    if (!matches.empty())
        fail("dependency", "already declared in [" + matches.front() + "]: " + name);
    if (!direct.is_null()) {
        if ((p.multi && p.meta.at("workspace").at("members").contains(name)) ||
            p.meta.at("sources").contains(name))
            fail("dependency", "use --as to avoid shadowing an existing dependency " + name);
    } else if (p.multi && p.meta.at("workspace").at("members").contains(name)) {
        if (!req.empty() && req != "workspace")
            fail("dependency", "local members use @workspace");
        req = "workspace";
    } else if (!p.meta.at("sources").contains(name)) {
        const auto idx = native_index(native_snapshot(opt, true));
        const auto &entries = idx.at("packages");
        if (!entries.contains(name))
            fail("dependency", "no native entry for " + name + ". Try cx search " + name + ".");
        string best;
        static const std::regex range(R"(^\^?[0-9]+\.[0-9]+\.[0-9]+$)");
        if (!req.empty() && !std::regex_match(req, range))
            fail("version", "expected x.y.z or ^x.y.z");
        for (const auto &v : entries.at(name).at("versions")) {
            string ver = v.at("version");
            if (!v.value("yanked", false) && (req.empty() || satisfies(ver, req)))
                best = ver;
        }
        if (best.empty())
            fail("version", "no active version matches " + name + " " + req);
        if (req.empty())
            req = "^" + best;
    } else if (req.empty())
        req = "^" + p.package(name, host(), 0, "").at("version").get<string>();
    auto file = edit(role, direct.is_null() ? Json(req) : direct, dir / "cx.toml");
    if (!origin.empty())
        edit("origins", origin, file);
    change(false);
    if (!opt.dry && !opt.json)
        std::cout << "Added " << name << " " << (direct.is_null() ? req : direct.dump()) << " to "
             << alias << "\n";
    return 0;
}
} // namespace cx
