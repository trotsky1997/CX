// SPDX-License-Identifier: Apache-2.0
#include "locked_sources.hpp"
#include <iostream>
#include "project_lock_context.hpp"
#include "output.hpp"
#include "upstream.hpp"
#include <algorithm>
#include <charconv>
#include <optional>
#include <set>

namespace cx {
namespace {
constexpr auto max_metadata = 64ull * 1024 * 1024;
constexpr auto max_archive = 512ull * 1024 * 1024;

bool hex_id(const string &id, size_t size = 64) {
    return id.size() == size && id.find_first_not_of("0123456789abcdef") == string::npos;
}
void require_sha(const string &id) {
    if (!hex_id(id))
        fail("integrity", "invalid locked source SHA-256");
}
void no_link(const Path &file) {
    if (fs::is_symlink(file))
        fail("path", "link or reparse point in offline source path");
}
Path location(const string &name) {
    auto full = fs::absolute(path(name));
    auto dir = full.root_path();
    for (auto &part : full.relative_path()) {
        if (part.empty() || part == ".")
            continue;
        if (part == "..") {
            dir = dir.parent_path();
            continue;
        }
        dir /= part;
        no_link(dir);
    }
    return dir;
}
Path below(const Path &root, const string &relative) {
    if (relative.contains('\0'))
        fail("path", "embedded NUL in locked source path");
    auto result = root;
    no_link(root);
    for (auto &part : path(relative)) {
        if (part.empty() || part == "." || part == ".." || part.has_root_path())
            fail("path", "invalid locked source path");
        result /= part;
        no_link(result);
    }
    return local(root, relative, "locked source");
}
string metadata(const Path &file, const string &label) {
    no_link(file);
    if (!fs::is_regular_file(file) || fs::file_size(file) > max_metadata)
        fail("lock", "expected a regular " + label + " no larger than 64 MiB");
    return read(file);
}
Json lock_document(const string &bytes) {
    auto parsed=parse_project_lock(bytes);
    if(!parsed)fail(parsed.error().code,parsed.error().message);
    if(parsed->at("requests").empty())fail("lock","expected a nonempty cx.lock");
    return std::move(*parsed);
}
void verify_tree(const Path &dir, const string &digest) {
    no_link(dir);
    if (!fs::is_directory(dir) || source_digest(dir) != digest)
        fail("integrity", "source tree differs from the locked SHA-256");
}
void copy_tree(const Path &dir, const Path &dest, const string &digest) {
    // Only these entries participate in source_digest. Do not propagate
    // unrelated files from a checkout or untrusted transfer directory.
    no_link(dir);
    if (!fs::create_directory(dest))
        fail("bundle", "source staging directory already exists");
    for (auto &file : fs::directory_iterator(dir)) {
        auto name = u8(file.path().filename());
        if (!package_metadata(name))
            continue;
        no_link(file.path());
        if (!file.is_regular_file())
            fail("path", "invalid package metadata file");
        fs::copy_file(file.path(), dest / file.path().filename());
    }
    no_link(dir / "src");
    for (auto &f : fs::recursive_directory_iterator(dir / "src")) {
        no_link(f.path());
        if (!f.is_regular_file() && !f.is_directory())
            fail("path", "special file in source tree");
    }
    fs::copy(dir / "src", dest / "src",
             fs::copy_options::recursive | fs::copy_options::skip_symlinks);
    verify_tree(dest, digest);
}

// The lock may contain two different versions or even two different trees
// for an identically named package on different targets. Index by request
// first, and deduplicate verified file content only by full source SHA-256.
struct Record {
    const Json *binding;
    string digest;
    Json description;
};
struct Inventory {
    Json selections = Json::array();
    Json table = Json::object();
    Json differences = Json::array();
    std::vector<Record> rows;
};

Strings separate(const string &text, char by) {
    Strings parts;
    for (size_t pos = 0;;) {
        auto next = text.find(by, pos);
        parts.push_back(text.substr(pos, next - pos));
        if (next == string::npos)
            return parts;
        pos = next + 1;
    }
}
string requested(Project &project, const Options &opt) {
    Strings roots;
    if (opt.workspace) {
        for (const auto &[member, _] : project.meta.at("workspace").at("members").items())
            roots.push_back(member);
    } else
        roots.push_back(opt.selector.empty() ? project.current : opt.selector);
    auto platform = opt.target.empty() ? host() : machine(opt.target);
    bool dev = false;
    if (opt.dev_dependencies)
        for (const auto &root : roots) {
            auto cfg = project.package(root, platform, opt.cpp, opt.experiment, opt.features);
            dev |= cfg.contains("devDependencies") && !cfg.at("devDependencies").empty();
        }
    return request_key(platform, roots, opt) + (dev ? "/dev" : "");
}

void describe_origin(Record &item) {
    auto &binding = *item.binding;
    auto &source = binding.at("release").at("source");
    auto &line = item.description;
    const auto index = binding.at("index").get<string>();
    line["registry"] = index;
    line["provider"] = "cx-index";
    if (source.contains("commit"))
        line["sourceCommit"] = source.at("commit");
    if (binding.contains("upstream")) {
        const auto &up = binding.at("upstream");
        const auto &origin = up.at("provenance");
        auto provider = up.at("provider").get<string>();
        line["provider"] = provider;
        if (origin.contains("commit"))
            line[provider == "cx" ? "sourceCommit" : "indexCommit"] = origin.at("commit");
        if (up.contains("sourceProvenance") && up.at("sourceProvenance").contains("commit"))
            line["sourceCommit"] = up.at("sourceProvenance").at("commit");
        if (binding.contains("model") && up.at("source").contains("sha256")) {
            auto digest = up.at("source").at("sha256").get<string>();
            require_sha(digest);
            line["archiveSha256"] = digest;
        }
    }
    for (auto name : {"sourceCommit", "indexCommit"})
        if (line.contains(name)) {
            auto id = line.at(name).get<string>();
            if (!hex_id(id, 40) && !hex_id(id))
                fail("lock", "invalid Git commit in locked package");
        }
}

// Compare local declarations without mounting any remote source. A lock can
// be inspected on a host without the selected compiler or target SDK.
void check_local(Inventory &out, Project &project, const string &key, const Strings &parts,
                 const Strings &roots, const string &id, const Json &node) {
    bool tool = node.at("role") == "host";
    auto name = tool && id.starts_with("host:") ? id.substr(5) : id;
    auto problem = [&](const string &field) {
        out.differences.push_back({{"request", key}, {"id", id}, {"field", field}});
    };
    if (project.dirs.contains(name) && !fs::is_regular_file(project.dirs.at(name) / "cx.toml"))
        fail("manifest", "missing local manifest for locked package " + name);
    if (!project.dirs.contains(name) || u8(project.dirs.at(name).lexically_relative(
                                            project.root)) != node.at("source").get<string>()) {
        problem("source");
        return;
    }
    auto &saved = node.at("config");
    auto platform = tool ? host() : machine(parts.at(0));
    if (tool && saved.at("platform") != platform.data())
        return; // The source kit can be checked on a different build host.
    bool top = !tool && std::ranges::find(roots, name) != roots.end();
    Strings features;
    if (top)
        for (size_t i = 5; i + 1 < parts.size(); ++i)
            if (parts[i] == "features")
                features = separate(parts[i + 1], ',');
    int cpp = 0;
    auto &language = parts.at(3);
    if (!tool && language != "default") {
        auto end = language.data() + language.size();
        auto result = std::from_chars(language.data(), end, cpp);
        if (result.ec != std::errc{} || result.ptr != end)
            fail("lock", "invalid language in lock request");
    }
    auto cfg =
        project.package(name, platform, cpp, tool || parts[2] == "-" ? "" : parts[2], features);
    cfg.erase("scenarios");
    bool dev = parts.back() == "dev" && parts[parts.size() - 2] != "features";
    if (!top || !dev || cfg.value("devDependencies", Json::object()).empty())
        cfg.erase("devDependencies");
    for (auto &[field, value] : cfg.items())
        if (!saved.contains(field) || saved.at(field) != value)
            problem(field);
    for (auto &[field, _] : saved.items())
        if (!cfg.contains(field))
            problem(field);
}
Inventory inventory(Project &project, const Json &document, const string &selection) {
    Inventory out;
    auto registries = registry_specs(project);
    auto &requests = document.at("requests");
    if (!selection.empty() && !requests.contains(selection))
        fail("locked", "no source selection " + selection + ". Run cx lock with the same options.");
    for (auto &[key, entry] : requests.items()) {
        if (!selection.empty() && key != selection)
            continue;
        auto parts = separate(key, '/');
        auto roots = entry.at("roots").get<Strings>();
        if (parts.size() < 5 || roots.empty() || join(roots, ",") != parts[1] ||
            entry.at("schema") != project_lock_schema || entry.at("resolver") != 2 ||
            !entry.at("packages").is_object() || machine(parts[0]).id != parts[0])
            fail("lock", "invalid locked selection " + key);
        auto checked=select_project_lock(document,key,roots,{},false);
        if(!checked)fail(checked.error().code,checked.error().message);
        for (const auto &name : roots)
            if (!entry.at("packages").contains(name) ||
                !entry.at("packages").at(name).at("registry").is_null())
                fail("lock", "missing local root in locked selection " + key);
        out.selections.push_back({{"request", key},
                                  {"roots", roots},
                                  {"target", parts[0]},
                                  {"packageOnly", entry.value("packageOnly", false)}});
        auto &table = out.table[key] = Json::object();
        for (auto &[id, node] : entry.at("packages").items()) {
            auto &binding = node.at("registry");
            if (binding.is_null()) {
                check_local(out, project, key, parts, roots, id, node);
                continue;
            }
            auto &release = binding.at("release");
            auto digest = release.at("source").at("sha256").get<string>();
            require_sha(digest);
            auto version = release.at("version").get<string>();
            auto role = node.at("role").get<string>();
            auto name = node.at("config").at("name").get<string>();
            if (version.empty() || name.empty() || node.at("config").at("version") != version ||
                (role != "host" && role != "target"))
                fail("lock", "invalid locked identity for " + id);
            table[id] = digest;
            Record item{&binding,
                        digest,
                        {{"request", key},
                         {"target", parts[0]},
                         {"id", id},
                         {"role", role},
                         {"name", name},
                         {"version", version},
                         {"sourceSha256", digest}}};
            describe_origin(item);
            if (binding.contains("upstream") && !binding.contains("vendorId")) {
                const auto &up = binding.at("upstream");
                auto index = binding.at("index").get<string>();
                if (index != "git" && up.at("spec") != registries.value(index, Json::object()))
                    out.differences.push_back(
                        {{"request", key}, {"id", id}, {"field", "registries." + index}});
            }
            out.rows.push_back(std::move(item));
        }
    }
    return out;
}

struct Kit {
    Path dir;
    string fingerprint;
};
Kit read_kit(const Options &opt, const Json &project, const Inventory &inventory, bool all) {
    auto dir = location(opt.source);
    auto manifest = metadata(below(dir, "bundle.json"), "bundle.json");
    auto digest = hash(manifest);
    if (!opt.expected.empty() && opt.expected != digest)
        fail("integrity", "unexpected bundle.json SHA-256");
    auto document = Json::parse(manifest, nullptr, false);
    auto bytes = metadata(below(dir, "cx.lock"), "bundle lock");
    if (!document.is_object() || document.at("lockSha256") != hash(bytes))
        fail("integrity", "offline bundle lock digest mismatch");
    auto lock = lock_document(bytes);
    auto &requests = lock.at("requests");
    const auto &index = document.at("sources");
    bool legacy = document.at("format") == "cx-offline/1";
    if (!legacy && document.at("format") != "cx-offline/2")
        fail("bundle", "unsupported offline source bundle");
    if (legacy && requests.size() != 1)
        fail("bundle", "a legacy source bundle must contain exactly one request");
    if (all && requests != project.at("requests"))
        fail("bundle", "bundle selections differ from the full project lock");
    for (auto &[key, table] : inventory.table.items()) {
        if (!requests.contains(key) || requests.at(key) != project.at("requests").at(key))
            fail("bundle", "bundle differs from the locked selection " + key);
        if (legacy ? document.at("request") != key || index != table
                   : !index.contains(key) || index.at(key) != table)
            fail("bundle", "source table differs from the project lock");
    }
    if (!legacy && all && index != inventory.table)
        fail("bundle", "extraneous source table in offline bundle");
    return {dir, digest};
}

struct Source {
    string state = "missing", cache = "missing", via = "none", reason;
    Path directory;
};

// Probe only archives already on disk. Local Git URLs identify a cache key,
// never a repository to open. A mutable ref or index is not needed here.
Path recover_git(const Path &root, const Record &item, Source &result, Temp *scratch) {
    auto &binding = *item.binding;
    auto &source = binding.at("release").at("source");
    auto provider = item.description.at("provider").get<string>();
    string url, commit, prefix;
    if (source.contains("git")) {
        url = source.at("git");
        commit = source.at("commit");
        prefix = source.value("path", ".");
    } else if (binding.contains("upstream")) {
        const auto &origin = binding.at("upstream").at("provenance");
        if (!origin.contains("git") || !origin.contains("commit"))
            return {};
        url = origin.at("git");
        commit = origin.at("commit");
        prefix = origin.value("path", ".");
        if (provider == "cx-index" || provider == "vendored") {
            prefix = prefix.empty() || prefix == "." ? "" : prefix + "/";
            prefix += "sources/" + source.at("project").get<string>();
            if (source.at("path") != ".")
                prefix += "/" + source.at("path").get<string>();
        } else if (provider != "cx" && !binding.contains("model"))
            return {};
    } else
        return {};
    auto cache = git_archive_key(root, url, commit);
    auto tar = below(root, cache + ".tar");
    if (!fs::exists(tar))
        return {};
    result.via = "git-archive";
    auto stamp = below(root, cache + ".sha256");
    if (!fs::is_regular_file(tar) || fs::file_size(tar) > max_archive ||
        !fs::is_regular_file(stamp) || fs::file_size(stamp) > 128 ||
        file_hash(tar) != trim(read(stamp)))
        fail("integrity", "damaged cached Git archive");
    if (!scratch)
        return {};
    // An index can physically contain several packages in the same archive.
    auto dir = scratch->dir / ("git-" + hash(cache));
    if (!fs::exists(dir))
        extract_archive(tar, dir, true);
    return prefix.empty() || prefix == "." ? dir : below(dir, prefix);
}
Path recover_archive(const Path &mirror, const Record &item, Source &result, Temp *scratch,
                     bool embedded = false) {
    if (mirror.empty() || !item.description.contains("archiveSha256"))
        return {};
    const auto &line = item.description;
    auto source = item.binding->at("upstream").at("source");
    auto name = line.at("registry").get<string>();
    auto digest = line.at("archiveSha256").get<string>();
    auto dir = embedded ? mirror : below(mirror, name);
    if (!fs::is_directory(dir))
        dir = mirror;
    Strings candidates{"archives/" + digest};
    if (source.contains("archivePath"))
        candidates.push_back(source.at("archivePath"));
    Path input;
    for (auto &candidate : candidates) {
        auto file = below(dir, candidate);
        if (!fs::exists(file))
            continue;
        input = file;
        break;
    }
    if (input.empty())
        return {};
    result.via = embedded ? "git-archive" : "archive";
    if (!fs::is_regular_file(input) || fs::file_size(input) > max_archive ||
        file_hash(input) != digest)
        fail("integrity", "damaged local package archive");
    for (const auto &patch : source.at("patches")) {
        if (!patch.contains("file"))
            fail("offline", "use a source bundle for patches outside the mirror");
        auto file = below(dir, patch.at("file"));
        if (!fs::is_regular_file(file))
            fail("offline", "missing local patch");
        if (fs::file_size(file) > 8 * 1024 * 1024 ||
            file_hash(file) != patch.at("sha256").get<string>())
            fail("integrity", "damaged local patch");
    }
    if (source.contains("conanExport"))
        fail("offline", "use a source bundle for Conan patch exports");
    if (!scratch)
        return {};
    Json binding = *item.binding;
    auto &up = binding.at("upstream");
    Registry registry{name, line.at("provider"), dir, up.at("provenance")};
    registry.offline = registry.dry = true;
    Options settings;
    settings.archive = u8(input);
    settings.offline = settings.locked = true;
    settings.target = line.at("role") == "host" ? host().id : line.at("target").get<string>();
    auto tree = install_upstream(scratch->dir, registry, settings, binding, up.at("adapter"));
    if (binding != *item.binding)
        fail("integrity", "archive did not reproduce the locked interface and release");
    return tree;
}
Path recover_local(const Path &root, const Path &mirror, const Record &item, Source &result,
                   Temp *scratch) {
    if (item.binding->contains("model")) {
        auto tree = recover_archive(mirror, item, result, scratch);
        if (!tree.empty() || result.via == "archive")
            return tree;
        auto embedded = recover_git(root, item, result, scratch);
        if (embedded.empty())
            return {};
        return recover_archive(embedded, item, result, scratch, true);
    }
    auto tree = recover_git(root, item, result, scratch);
    if (!tree.empty() || result.via == "git-archive")
        return tree;
    auto &release = item.binding->at("release");
    auto &src = release.at("source");
    if (src.contains("git") || item.description.at("provider") == "cx")
        return {};
    if (!mirror.empty()) {
        auto dir = below(mirror, "sources/" + src.at("project").get<string>());
        if (src.at("path") != ".")
            dir = below(dir, src.at("path"));
        if (fs::is_directory(dir)) {
            result.via = "checkout";
            return dir;
        }
    }
    if (item.binding->at("index") == "cx-index") {
        result.via = "checkout";
        return native_source(root, release, true);
    }
    return {};
}
Source inspect(const Path &root, const Path &mirror, const Kit &kit,
               const std::vector<const Record *> &records, Temp *scratch) {
    Source result;
    const auto &digest = records.front()->digest;
    try {
        auto dest = below(root, ".cx/store/" + digest);
        if (fs::exists(dest)) {
            result.cache = "damaged";
            verify_tree(dest, digest);
            result.cache = "verified";
        }
        if (!kit.dir.empty()) {
            // Check transferred bytes even when the receiver already has a copy.
            result.via = "bundle";
            auto source = below(kit.dir, "store/" + digest);
            if (fs::exists(source)) {
                verify_tree(source, digest);
                result.directory = source;
            }
        } else if (result.cache == "verified") {
            result.via = "cache";
            result.directory = dest;
        } else {
            for (const auto *item : records) {
                Path recovered;
                try {
                    recovered = recover_local(root, mirror, *item, result, scratch);
                } catch (const internal::Failure &e) {
                    if (e.code != "source" && e.code != "offline" && e.code != "missing")
                        throw;
                    result.via = "none";
                    result.reason = e.code;
                    continue;
                }
                if (!recovered.empty()) {
                    verify_tree(recovered, digest);
                    if (scratch)
                        result.directory = recovered;
                }
                if (!result.directory.empty() || result.via != "none")
                    break;
            }
        }
        if (!result.directory.empty()) {
            result.state = "verified";
            result.reason.clear();
        } else if (result.reason.empty())
            result.reason = "missing";
    } catch (const internal::Failure &e) {
        result.reason = e.code;
        if (e.code != "source" && e.code != "offline" && e.code != "missing") {
            result.state = "damaged";
            if (result.via == "none")
                result.cache = "damaged";
        }
    } catch (const fs::filesystem_error &) {
        result.state = "damaged";
        result.reason = "filesystem";
    }
    return result;
}

using Sources = std::map<string, Source>;

struct Staging {
    Path dir;
    explicit Staging(const Path &parent) : dir(parent / (".cx-locked-" + nonce())) {
        if (!fs::create_directory(dir))
            fail("bundle", "cannot reserve package staging directory");
    }
    Staging(const Staging &) = delete;
    ~Staging() {
        std::error_code ec;
        if (!dir.empty())
            fs::remove_all(dir, ec);
    }
    void publish(const Path &destination) {
        no_link(destination);
        if (fs::exists(destination))
            fail("stale", "destination was created during source transfer");
        fs::rename(dir, destination);
        dir.clear();
    }
};
void unchanged(const Path &root, const string &bytes) {
    if (metadata(root / "cx.lock", "project lock") != bytes)
        fail("stale", "cx.lock changed during source verification");
}

string export_all(const Path &root, const Path &out, const string &bytes, const Json &table,
                  const Sources &sources) {
    if (fs::exists(out) || inside(root / ".cx", out))
        fail("bundle", "--out needs a new directory outside the project cache");
    for (const auto &[_, source] : sources)
        if (inside(source.directory, out))
            fail("bundle", "--out must not overlap a selected source directory");
    fs::create_directories(out.parent_path());
    Staging stage(out.parent_path());
    fs::create_directory(stage.dir / "store");
    for (auto &[digest, source] : sources)
        copy_tree(source.directory, stage.dir / "store" / digest, digest);
    Json manifest = {{"format", "cx-offline/2"}, {"lockSha256", hash(bytes)}, {"sources", table}};
    auto inventory = manifest.dump(2) + "\n";
    if (inventory.size() > max_metadata)
        fail("bundle", "offline metadata exceeds 64 MiB");
    write(stage.dir / "cx.lock", bytes);
    write(stage.dir / "bundle.json", inventory);
    unchanged(root, bytes);
    stage.publish(out);
    return hash(inventory);
}

size_t restore_all(const Path &root, const string &bytes, const Sources &sources) {
    if (std::ranges::all_of(sources, [](auto &e) { return e.second.cache == "verified"; }))
        return 0;
    auto cache = below(root, ".cx");
    fs::create_directories(cache);
    Lock lock(below(root, ".cx/build.lock"));
    unchanged(root, bytes);
    auto store = below(root, ".cx/store");
    Staging stage(cache);
    Strings pending;
    for (auto &[digest, source] : sources) {
        auto dest = below(root, ".cx/store/" + digest);
        if (fs::exists(dest)) {
            verify_tree(dest, digest);
            continue;
        }
        pending.push_back(digest);
        copy_tree(source.directory, stage.dir / digest, digest);
    }
    unchanged(root, bytes);
    if (!fs::exists(store)) {
        // A new checkout sees the complete verified tree in a single rename.
        stage.publish(store);
        return pending.size();
    }
    // Existing stores may contain unrelated selections. Never replace or
    // delete them. If a commit fails, retract only this operation's inserts.
    size_t written = 0;
    try {
        for (auto &sha : pending) {
            auto dest = below(root, ".cx/store/" + sha);
            if (fs::exists(dest))
                fail("stale", "an incoming source was concurrently populated");
            fs::rename(stage.dir / sha, dest);
            ++written;
        }
        unchanged(root, bytes);
    } catch (...) {
        bool kept = false;
        while (written) {
            auto &sha = pending[--written];
            try {
                auto file = below(root, ".cx/store/" + sha);
                verify_tree(file, sha);
                fs::rename(file, stage.dir / sha);
            } catch (const std::exception &) {
                kept = true;
            }
        }
        if (kept)
            fail("stale",
                 "concurrent source changes prevented full rollback. Run cx fetch --check.");
        throw;
    }
    return written;
}

bool filtered(const Options &opt) {
    return opt.workspace || opt.dev_dependencies || !opt.selector.empty() || !opt.target.empty() ||
           opt.cpp || !opt.experiment.empty() || !opt.features.empty() || !opt.compiler.empty() ||
           !opt.runtime.empty() || opt.cuda || opt.cudnn || opt.cublas || !opt.cuda_arch.empty() ||
           opt.wasm_simd || opt.wasm_exceptions || opt.wasm_reactor || !opt.wasm_exports.empty() ||
           opt.channel_preview;
}

// A prune decision is based exclusively on declaration mismatches. Never
// infer it from a missing store, archive, checkout, registry or compiler.
int prune(const Options &opt) {
    if (opt.locked || filtered(opt) || !opt.index_dir.empty())
        fail("arguments", "--prune-stale inspects the entire lock. Omit --locked, --index-dir "
                          "and selection filters.");
    Project project(fs::current_path());
    const auto &root = project.root;
    const auto bytes = metadata(root / "cx.lock", "cx.lock");
    auto lock = lock_document(bytes);
    auto differences = inventory(project, lock, "").differences;
    auto &entries = lock.at("requests");
    std::set<string> stale;
    for (const auto &diff : differences)
        stale.insert(diff.at("request").get<string>());
    Strings retained;
    for (auto &[key, _] : entries.items())
        if (!stale.contains(key))
            retained.push_back(key);

    const auto before = hash(bytes);
    const auto plan = hash(Json::array({"cx-lock-prune/1", before, differences}).dump());
    if (!opt.expected.empty() && opt.expected != plan)
        fail("stale", "the prune plan changed. Review cx lock --prune-stale --dry-run again.");
    bool blocked = retained.empty();
    bool apply = !opt.dry && !blocked && !stale.empty();
    auto after = before;
    Strings hints;
    if (blocked)
        hints.emplace_back("Run cx lock for at least one current selection before pruning.");
    else if (opt.dry && !stale.empty())
        hints.emplace_back("Review candidates and differences before running "
                           "cx lock --prune-stale --plan-sha256 " +
                           plan);
    unchanged(root, bytes);
    if (apply) {
        fs::create_directories(below(root, ".cx"));
        Lock guard(below(root, ".cx/build.lock"));
        Project fresh(root);
        if (fresh.root != root || inventory(fresh, lock, "").differences != differences)
            fail("stale", "local declarations changed while preparing to prune cx.lock");
        for (const auto &key : stale)
            entries.erase(key);
        auto next = lock.dump(2) + "\n";
        if (next.size() > max_metadata)
            fail("lock", "pruned lock exceeds the 64 MiB limit");
        after = hash(next);
        unchanged(root, bytes);
        write(root / "cx.lock", next);
    }
    string status = blocked         ? "blocked"
                    : stale.empty() ? "unchanged"
                    : apply         ? "pruned"
                                    : "preview";
    if (opt.json) {
        Json report = {{"format", "cx-lock-prune/1"},
                       {"schema", 1},
                       {"command", "lock"},
                       {"action", "prune-stale"},
                       {"status", status},
                       {"ok", !blocked},
                       {"exitCode", blocked ? 1 : 0},
                       {"offline", true},
                       {"compilerChecked", false},
                       {"dryRun", opt.dry},
                       {"applied", apply},
                       {"planSha256", plan},
                       {"previousSha256", before},
                       {"lockSha256", after},
                       {"candidates", stale},
                       {"retained", retained},
                       {"differences", differences},
                       {"hints", hints}};
        std::cout << json_text(report);
    } else {
        for (const auto &diff : differences)
            std::cout << "changed  " << diff.at("request").get<string>() << "  "
                 << diff.at("id").get<string>() << "." << diff.at("field").get<string>() << "\n";
        std::cout << status << "  " << stale.size() << " stale, " << retained.size() << " current\n";
        for (const auto &hint : hints)
            std::cout << hint << "\n";
    }
    return blocked ? 1 : 0;
}

int exchange(const Options &opt, const LockedSources &mode) {
    if (opt.install_sdk || opt.with_sdk || !opt.archive.empty() || !opt.arg.empty() ||
        (mode.check && !opt.out.empty()) || (!opt.source.empty() && !opt.index_dir.empty()))
        fail("arguments", "locked source checks and transfers use --from or --index-dir, "
                          "without SDK installation or --archive");
    if (mode.all && filtered(opt))
        fail("arguments", "--all-locked selects every request and cannot take a selection filter");
    Project project(fs::current_path());
    const auto &root = project.root;
    auto bytes = metadata(root / "cx.lock", "cx.lock");
    auto lock = lock_document(bytes);
    auto items = inventory(project, lock, mode.all ? "" : requested(project, opt));
    Kit kit;
    if (!opt.source.empty())
        kit = read_kit(opt, lock, items, mode.all);
    auto mirror = opt.index_dir.empty() ? Path{} : location(opt.index_dir);
    if (!mirror.empty() && !fs::is_directory(mirror))
        fail("path", "--index-dir needs a local directory");
    auto out = opt.out.empty() ? Path{} : location(opt.out);
    const bool exporting = !out.empty();
    Json report = {{"format", "cx-locked-sources/1"},
                   {"schema", 1},
                   {"command", "fetch"},
                   {"action", mode.check  ? "check"
                              : exporting ? "export"
                                          : "restore"},
                   {"offline", true},
                   {"allLocked", mode.all},
                   {"compilerChecked", false},
                   {"lockSha256", hash(bytes)},
                   {"requests", items.selections},
                   {"differences", items.differences},
                   {"sources", Json::array()}};
    std::map<string, std::vector<const Record *>> groups;
    for (auto &record : items.rows)
        groups[record.digest].push_back(&record);
    std::optional<Temp> scratch;
    if (!mode.check && kit.dir.empty())
        scratch.emplace();
    Sources sources;
    size_t verified = 0, missing = 0, damaged = 0, restored = 0;
    for (auto &[digest, records] : groups) {
        auto &source = sources[digest] =
            inspect(root, mirror, kit, records, scratch ? &*scratch : nullptr);
        if (source.state == "verified")
            ++verified;
        else if (source.state == "missing")
            ++missing;
        else
            ++damaged;
    }
    bool blocked = missing || damaged || !items.differences.empty();
    unchanged(root, bytes);
    if (!mode.check && !blocked) {
        if (exporting)
            kit.fingerprint = export_all(root, out, bytes, items.table, sources);
        else
            restored = restore_all(root, bytes, sources);
    }
    for (auto &record : items.rows) {
        auto &line = record.description;
        const auto &source = sources.at(record.digest);
        line["status"] = source.state;
        line["cacheBefore"] = source.cache;
        line["via"] = source.via;
        if (!source.reason.empty())
            line["reason"] = source.reason;
        report["sources"].push_back(std::move(line));
    }
    if (!kit.fingerprint.empty())
        report["bundleSha256"] = kit.fingerprint;
    report["counts"] = {{"requests", items.table.size()},
                        {"packages", items.rows.size()},
                        {"distinct", groups.size()},
                        {"verified", verified},
                        {"missing", missing},
                        {"damaged", damaged},
                        {"restored", restored}};
    report["status"] = blocked      ? "blocked"
                       : mode.check ? "ready"
                       : exporting  ? "exported"
                                    : "restored";
    report["exitCode"] = blocked ? 1 : 0;
    report["ok"] = !blocked;
    Strings hints;
    if (!items.differences.empty())
        hints.push_back("Run cx lock for changed selections. To review obsolete selections, "
                        "run cx lock --prune-stale --dry-run.");
    if (damaged)
        hints.push_back(
            "Inspect damaged sources and archives. Move damaged entries aside before restoring.");
    if (missing || damaged) {
        hints.push_back("Use cx fetch --all-locked --offline to recover from cached Git commits. "
                        "For local archives add --index-dir MIRROR with archives/<archiveSha256>.");
        hints.push_back("On a prepared checkout run cx fetch --all-locked --out KIT. "
                        "Transfer KIT and run cx fetch --all-locked --from KIT --sha256 DIGEST.");
    }
    report["hints"] = hints;
    if (opt.json)
        std::cout << json_text(report);
    else {
        for (auto &line : report.at("sources"))
            std::cout << line.at("status").get<string>() << "  " << line.at("id").get<string>() << "@"
                 << line.at("version").get<string>() << "  " << line.at("request").get<string>()
                 << "  sha256:" << line.at("sourceSha256").get<string>() << "\n";
        for (auto &change : items.differences)
            std::cout << "changed  " << change.at("request").get<string>() << "  "
                 << change.at("id").get<string>() << "." << change.at("field").get<string>()
                 << "\n";
        std::cout << report.at("status").get<string>() << "  " << verified << " verified, " << missing
             << " missing, " << damaged << " damaged, " << restored << " restored\n";
        if (!kit.fingerprint.empty())
            std::cout << "bundle.json  " << kit.fingerprint << "\n";
        for (auto &hint : hints)
            std::cout << hint << "\n";
    }
    return blocked ? 1 : 0;
}
} // namespace

int prune_locked_sources(const Options &options) {
    try {
        return prune(options);
    } catch (const Json::exception &) {
        fail("lock", "invalid package identity or lock selection");
    }
}

int locked_sources(const Options &options, const LockedSources &mode) {
    try {
        return exchange(options, mode);
    } catch (const Json::exception &) {
        fail("lock", "invalid package identity, selection or offline bundle metadata");
    }
}
} // namespace cx
