// SPDX-License-Identifier: Apache-2.0
#include "review_dependencies.hpp"
#include <iostream>
#include "manifest.hpp"
#include "inputs.hpp"
#include <sstream>
#include "upstream.hpp"
#include <algorithm>
#include <regex>

namespace cx {
namespace {
constexpr size_t maximum_choices = 16;
constexpr size_t maximum_proposal = 64u << 20;
struct Declaration {
    string alias, role, file;
    Json before, after;
};

std::pair<string, string> split_request(const string &selection) {
    auto separator = selection.find('=');
    static const std::regex alias("^[a-z][a-zA-Z0-9_-]{0,62}$");
    if (separator == string::npos || separator + 1 == selection.size() || selection.size() > 512 ||
        selection.find_first_of("\r\n") != string::npos || selection.contains('\0') ||
        !std::regex_match(selection.substr(0, separator), alias))
        fail("arguments", "use --dependency ALIAS=REGISTRY:NAME@VERSION or ALIAS=git@REF");
    return {selection.substr(0, separator), selection.substr(separator + 1)};
}

Json new_spec(const string &alias, const Json &original, const string &request) {
    if (request.starts_with("git@")) {
        // A ref change cannot change the repository, subdirectory or package.
        // The selected release and commit are recorded in the new lock.
        if (!original.is_object() || !original.contains("git") || request.size() == 4)
            fail("change", "git@REF requires an existing direct Git dependency");
        auto spec = original;
        spec["ref"] = request.substr(4);
        spec.erase("version");
        return spec;
    }
    auto c = coordinate(request.contains(':') ? request : "cx-index:" + request);
    if (c.registry == "git" || c.registry == "host" || c.registry == "all")
        fail("change", "choose a registered package or change the current Git ref");
    if (c.version.empty())
        fail("change", "state the reviewed version in REGISTRY:NAME@VERSION");
    if (!request.contains(':')) {
        // Bare names are a same-package shorthand, never consent to move an
        // existing Git or upstream dependency to the default registry.
        if (c.name != alias || upstream_locator(original))
            fail("change", "switching packages or registries requires REGISTRY:NAME@VERSION");
        static const std::regex exact("[0-9]+\\.[0-9]+\\.[0-9]+");
        if (!std::regex_match(c.version, exact))
            fail("change", "give an exact native version or use REGISTRY:NAME@VERSION");
        return c.version;
    }
    return c.str();
}

Declaration declaration(const Project &project, const string &selector, const Tree &base,
                        const string &request) {
    auto [alias, value] = split_request(request);
    if (project.dirs.contains(alias) || project.meta.at("sources").contains(alias))
        fail("change", "an editable source or workspace member cannot be replaced by a registry");
    Declaration result;
    result.alias = alias;
    for (auto &file : manifest_files(project.dirs.at(selector))) {
        auto key = u8(file.lexically_relative(project.root));
        const auto &bytes = base.at(key);
        auto doc = parse_toml(bytes, key);
        if (doc.contains("origins") && doc.at("origins").contains(alias))
            fail("change", "replacing a verified origin binding needs a separate adapter review");
        for (auto role : {"dependencies", "dev-dependencies", "private-dependencies"}) {
            if (!doc.contains(role) || !doc.at(role).contains(alias))
                continue;
            if (!result.file.empty() || bytes.starts_with("# Managed by cx pin."))
                fail("change", "select one unambiguous dependency declaration for " + alias);
            result.file = key;
            result.role = role;
            result.before = doc.at(role).at(alias);
        }
    }
    if (result.file.empty() || result.before == "workspace")
        fail("change",
             "expected one unconditional registry dependency in " + selector + ": " + alias);
    result.after = new_spec(alias, result.before, value);
    if (result.after == result.before)
        fail("change", "the requested dependency is already declared");
    return result;
}

string replace(const string &contents, const Declaration &d) {
    auto expected = parse_toml(contents, d.file);
    if (expected.at(d.role).at(d.alias) != d.before)
        fail("integrity", "dependency no longer has the original declaration");
    expected[d.role][d.alias] = d.after;
    auto removed = edit_toml(contents, d.role, d.alias, nullptr);
    auto edited = edit_toml(removed, d.role, d.alias, d.after);
    if (parse_toml(edited, d.file) != expected)
        fail("integrity", "the trial would change another declaration");
    return edited;
}

void require_static(const Plan &plan) {
    if (plan.roots.size() != 1)
        fail("change", "select a single workspace member with -p for dependency trials");
    if (!plan.issues.empty())
        fail("change", join(plan.issues, ", "));
    for (const auto &[id, node] : plan.nodes)
        if (node.is_host || !node.tools.empty() ||
            !node.cfg.value("generate", Json::object()).empty() ||
            (node.cfg.contains("native") && node.cfg.at("native").contains("generateHeader")))
            fail("change", "dependency trials cannot run build tools or generators: " + id);
}

string package_id(const Plan &plan, const string &alias, const Json &spec) {
    string id;
    if (spec.is_object())
        id = "git:" + spec.value("package", alias);
    else if (upstream_locator(spec))
        id = coordinate(spec.get<string>()).package();
    else
        id = "cx-index:" + alias;
    const auto &root = plan.nodes.at(plan.roots.front());
    auto contains = [&](const Strings &set) {
        return std::find(set.begin(), set.end(), id) != set.end();
    };
    if (!plan.nodes.contains(id) || !plan.nodes.at(id).registry.is_object() ||
        (!contains(root.deps) && !contains(root.dev_deps) && !contains(root.private_deps)))
        fail("change", "the selected package does not directly use " + id);
    const auto &binding = plan.nodes.at(id).registry;
    if (upstream_locator(spec) &&
        (!binding.contains("upstream") || binding.at("upstream").at("request") != spec))
        fail("change", "the selected source differs from the requested dependency " + alias);
    return id;
}

Json packages(const Plan &plan) {
    Json out = Json::object();
    for (const auto &[key, node] : plan.nodes) {
        if (node.registry.is_null())
            continue;
        const auto &binding = node.registry;
        const auto &release = binding.at("release");
        const auto up = binding.value("upstream", Json::object());
        auto info = Json{{"package", key},
                         {"name", node.cfg.at("name")},
                         {"version", release.at("version")},
                         {"provider", up.value("provider", "cx-index")},
                         {"sourceSha256", release.at("source").at("sha256")},
                         {"selectionId", hash(binding.dump())},
                         {"exports", node.cfg.value("exports", Strings{})}};
        auto provenance = up.value("provenance", Json::object());
        for (auto name : {"commit", "transport", "format"})
            if (provenance.contains(name))
                info[name] = provenance.at(name);
        if (up.contains("sourceProvenance") && up.at("sourceProvenance").contains("commit"))
            info["sourceCommit"] = up.at("sourceProvenance").at("commit");
        if (release.at("source").contains("commit"))
            info["sourceCommit"] = release.at("source").at("commit");
        out[key] = std::move(info);
    }
    return out;
}

Json changes(const Json &before, const Json &after) {
    Json result = Json::object();
    for (auto &[id, old] : before.items())
        if (!after.contains(id) || after.at(id) != old)
            result[id] = {{"before", old}, {"after", after.value(id, Json(nullptr))}};
    for (auto &[id, current] : after.items())
        if (!before.contains(id))
            result[id] = {{"before", nullptr}, {"after", current}};
    return result;
}

Path location(const Path &base, size_t slot) {
    if (slot == 0 || slot > maximum_choices)
        fail("integrity", "invalid dependency alternative number");
    auto key = "choice-" + std::to_string(slot);
    auto dir = local(base, key, "dependency alternative");
    if (dir != base / path(key) || fs::is_symlink(dir))
        fail("integrity", "linked dependency alternative");
    return dir;
}

void freeze_one(const Plan &original, const Compiler &cc, const Options &options, const Path &dir,
                const Tree &source, const string &request, Json &record) {
    const string &member = original.roots.front();
    auto settings = options;
    settings.selector = member;
    settings.workspace = false;
    settings.locked = false;
    settings.dry = true; // Never update the caller's registry metadata cache.
    settings.registry_base = original.root;
    Temp trial;
    stage(source, trial.dir);
    write(trial.dir / "cx.lock", record.at("testLock"));
    stage_packages(dir / "resolved/.cx/store", trial.dir);
    auto declaration_info = declaration(Project(trial.dir), member, source, request);
    auto &d = declaration_info;
    auto edited = replace(source.at(d.file), d);
    write(local(trial.dir, d.file, "trial manifest"), edited);

    Project candidate(trial.dir);
    auto resolved = plans(candidate, settings);
    auto &plan = resolved.at(0);
    require_static(plan);
    if (plan.target.id != original.target.id || plan.roots != original.roots ||
        compiler_for(plan, settings).data() != cc.data())
        fail("change", "a dependency alternative cannot change the target, selection or toolchain");
    auto before = packages(original), after = packages(plan);
    auto old_id = package_id(original, d.alias, d.before);
    auto new_id = package_id(plan, d.alias, d.after);

    const auto slot = record.at("dependencyCandidates").size() + 1;
    auto folder = location(dir, slot);
    auto stored = plan;
    stored.root = folder;
    fs::create_directories(stored.root);
    write(stored.root / "cx.lock", record.at("testLock"));
    for (auto &[id, node] : stored.nodes)
        if (node.registry.is_null())
            node.dir = (stored.root / node.dir.lexically_relative(trial.dir)).lexically_normal();
    cache_sources(stored);
    update_lock(stored, cc, settings);
    auto lock = read(stored.root / "cx.lock");
    std::set<string> sources;
    for (const auto &[_, item] : after.items())
        sources.insert(item.at("sourceSha256").get<string>());
    Json info = {{"request", request},
                 {"slot", slot},
                 {"sourceIds", sources},
                 {"package", member},
                 {"alias", d.alias},
                 {"role", d.role},
                 {"manifest", d.file},
                 {"manifestSha256", hash(edited)},
                 {"lockSha256", hash(lock)},
                 {"before", before.at(old_id)},
                 {"after", after.at(new_id)},
                 {"changes", changes(before, after)},
                 {"closureId", hash(after.dump())},
                 {"behavior", "not-run"}};
    info["id"] = hash(info.dump());
    write(folder / "candidate.toml", edited);
    record["dependencyCandidates"][request] = std::move(info);
}

string verified_bytes(const Path &root, const string &key, const Json &digest) {
    const auto file = local(root, key, "frozen proposal");
    if (file != root / path(key) || fs::is_symlink(file) || !fs::is_regular_file(file) ||
        fs::file_size(file) > maximum_proposal)
        fail("integrity", "missing, linked or oversized dependency proposal: " + key);
    auto bytes = read(file);
    if (digest != hash(bytes))
        fail("integrity", "frozen dependency proposal changed: " + key);
    return bytes;
}

bool valid_tree(const Path &file, const string &key) {
    try {
        return !fs::is_symlink(file) && fs::is_directory(file) && source_digest(file) == key;
    } catch (const std::exception &) {
        return false;
    }
}

void verify_store(const DependencyTrial &candidate) {
    const auto &store = candidate.store;
    if (!fs::is_directory(store) || fs::is_symlink(store))
        fail("integrity", "missing frozen dependency store");
    auto expected = candidate.evidence.at("sourceIds").get<std::set<string>>();
    static const std::regex sha("[a-f0-9]{64}");
    for (const auto &item : fs::directory_iterator(store)) {
        auto key = u8(item.path().filename());
        if (!expected.erase(key) || !std::regex_match(key, sha) || fs::is_symlink(item.path()) ||
            !valid_tree(item.path(), key))
            fail("integrity", "a frozen dependency tree changed");
    }
    auto selected = candidate.evidence.at("after").at("sourceSha256").get<string>();
    if (!expected.empty() || !std::regex_match(selected, sha) ||
        !fs::is_directory(store / selected))
        fail("integrity", "missing the selected alternative's source");
}

DependencyTrial read_trial(const Path &dir, const Json &record, const Tree &base,
                           const string &request) {
    auto [alias, value] = split_request(request);
    if (!record.contains("dependencyCandidates") ||
        !record.at("dependencyCandidates").contains(request))
        fail("change", "the requested dependency was not authorized when saving this baseline");
    auto meta = record.at("dependencyCandidates").at(request);
    const auto id = meta.at("id").get<string>();
    meta.erase("id");
    if (hash(meta.dump()) != id || meta.at("request") != request || meta.at("alias") != alias ||
        meta.at("behavior") != "not-run")
        fail("integrity", "inconsistent dependency proposal");
    meta["id"] = id;
    const auto folder = location(dir, meta.at("slot").get<size_t>());
    auto edited = verified_bytes(folder, "candidate.toml", meta.at("manifestSha256"));
    auto lock = verified_bytes(folder, "cx.lock", meta.at("lockSha256"));
    auto store = local(folder, ".cx/store", "trial store");
    if (store != folder / ".cx/store")
        fail("integrity", "linked frozen package store");
    const string file = meta.at("manifest"), role = meta.at("role");
    if (!base.contains(file) ||
        (role != "dependencies" && role != "dev-dependencies" && role != "private-dependencies"))
        fail("integrity", "unknown dependency declaration");
    auto previous = parse_toml(base.at(file), file).at(role).at(alias);
    auto replacement = new_spec(alias, previous, value);
    if (replace(base.at(file), {alias, role, file, previous, replacement}) != edited)
        fail("integrity", "unreviewed manifest change");
    DependencyTrial result{request,         file,  std::move(edited),
                           std::move(lock), store, std::move(meta)};
    verify_store(result);
    return result;
}
} // namespace

// A plan lists every resolved package, including unused ones. Attribute a
// dependency only to a selected test or call, following actual scanner edges.
// This never asserts that a particular library function ran.
Json review_inputs(const Path &root, const Json &build, const Json &observation) {
    Json out = Json::object();
    if (!build.is_object() || !build.contains("recordedInputs") ||
        hash(build.at("recordedInputs").dump()) != build.value("sourceInputId", ""))
        return out;
    const auto &files = build.at("recordedInputs").at("files");
    const auto &units = build.at("units");
    const bool call = observation.contains("program");
    if (call) {
        Json keys = Json::array();
        for (const auto &unit : units)
            keys.push_back(unit.at("key"));
        if (observation.at("program") != hash(keys.dump()))
            return out;
    } else if (observation.value("sourceInputId", "") !=
                   build.at("sourceInputId").get_ref<const string &>() ||
               observation.value("skipped", 0) || !observation.contains("imports"))
        return out;

    std::map<string, string> by_id, by_digest;
    for (const auto &[id, node] : build.at("plan").at("packages").items()) {
        const auto &reg = node.at("registry");
        if (!reg.is_object())
            continue;
        auto key = reg.at("release").at("source").at("sha256").get<string>();
        by_id[id] = key;
        if (!by_digest.emplace(key, id).second)
            by_digest[key].clear(); // ambiguous ownership
    }
    std::map<string, const Json *> modules, tests;
    for (const auto &unit : units) {
        if (unit.at("module") != "")
            modules[unit.at("module").get<string>()] = &unit;
        if (unit.at("test") != "")
            tests[unit.at(call ? "test" : "label").get<string>()] = &unit;
    }
    // Keep header evidence scoped to each reachable translation unit. The
    // aggregate digest list also includes scanned, rejected and omitted files.
    std::map<const Json *, Json> cache;
    auto inputs = [&](const Json &unit) -> const Json & {
        auto [it, added] = cache.emplace(&unit, Json::object());
        auto &refs = it->second;
        if (!added)
            return refs;
        const auto &id = unit.at("package").get_ref<const string &>();
        if (by_id.contains(id))
            refs[id] = by_id.at(id);
        if (!unit.contains("localKey") || id == "@std")
            return refs;
        auto object = path(unit.at("object").get<string>());
        auto rel = u8(object.lexically_relative(root));
        if (!rel.starts_with(".cx/") || local(root, rel, "review object") != object)
            return refs;
        auto scan = local(root, rel + ".scan", "review scan");
        auto index = local(root, rel + ".scan.json", "review scan index");
        if (!fs::is_regular_file(index) || fs::is_symlink(index))
            return refs;
        auto receipt = Receipt::load(scan);
        auto text = read(index);
        if (receipt.output != hash(text))
            return refs;
        auto meta = Json::parse(text, nullptr, false);
        if (!meta.is_object() ||
            meta.value("key", "") != unit.at("localKey").get_ref<const string &>())
            return refs;
        std::istringstream lines(receipt.deps);
        string file;
        auto prefix = u8(root / ".cx/store") + "/";
        while (std::getline(lines, file)) {
            if (!file.starts_with(prefix))
                continue;
            auto key = file.substr(prefix.size(), 64);
            if (!by_digest.contains(key) || by_digest.at(key).empty() ||
                file.size() <= prefix.size() + 64 || file[prefix.size() + 64] != '/')
                continue;
            auto name = u8(path(file).lexically_relative(root));
            if (path(file).lexically_normal() == path(file) && files.contains(name))
                refs[by_digest.at(key)] = key;
        }
        return refs;
    };
    auto trace = [&](const string &name, const string &entry) {
        if (!tests.contains(entry))
            return;
        std::set<const Json *> seen;
        std::vector<const Json *> pending{tests.at(entry)};
        while (!pending.empty()) {
            auto unit = pending.back();
            pending.pop_back();
            if (!seen.insert(unit).second)
                continue;
            auto &refs = inputs(*unit);
            for (const auto &[id, digest] : refs.items())
                out[name][id] = digest;
            for (const auto &item : unit->at("imports"))
                if (auto m = modules.find(item.get<string>()); m != modules.end())
                    pending.push_back(m->second);
        }
    };
    if (call)
        trace("call", "cx-call");
    else
        for (const auto &[name, _] : observation.at("cases").items())
            if (observation.at("imports").contains(name))
                trace("test/" + name, observation.at("imports").at(name).at("source"));
    return out;
}

Json review_coverage(const Json &prior, const Json &now, const Json &chosen) {
    auto selected = [](const Json &report, const Json &source) {
        std::set<string> names;
        auto match = [&](const string &name, const Json &refs) {
            if (refs.value(source.at("package").get<string>(), "") ==
                source.at("sourceSha256").get_ref<const string &>())
                names.insert(name);
        };
        if (report.contains("registryInputs"))
            for (const auto &[name, refs] : report.at("registryInputs").items())
                match(name, refs);
        for (const auto &[name, call] : report.at("scenarios").items())
            if (call.contains("registryInputs") && call.at("registryInputs").contains("call"))
                match("scenario/" + name, call.at("registryInputs").at("call"));
        return names;
    };
    auto before = selected(prior, chosen.at("before"));
    auto after = selected(now, chosen.at("after"));
    Strings shared;
    std::set_intersection(before.begin(), before.end(), after.begin(), after.end(),
                          std::back_inserter(shared));
    return {{"before", before},
            {"after", after},
            {"shared", shared},
            {"scope", "selected module imports and includes"},
            {"runtimePath", "unverified"}};
}

void freeze_dependencies(const Plan &original, const Compiler &cc, const Options &options,
                         const Path &dir, const Tree &source, const DependencySelection &selection,
                         Json &record) {
    if (selection.requests.empty())
        return;
    require_static(original);
    if (selection.requests.size() > maximum_choices)
        fail("change", "freeze up to 16 dependency alternatives per baseline");
    record["dependencyCandidates"] = Json::object();
    for (const auto &request : selection.requests) {
        if (record.at("dependencyCandidates").contains(request))
            fail("change", "duplicate dependency alternative");
        freeze_one(original, cc, options, dir, source, request, record);
        (void)read_trial(dir, record, source, request);
    }
}

std::vector<DependencyTrial> dependency_trials(const Path &dir, const Json &record,
                                               const Tree &base,
                                               const DependencySelection &selection) {
    std::vector<DependencyTrial> trials;
    if (!selection.selected())
        return trials;
    Strings names = selection.requests;
    if (selection.all) {
        if (!record.contains("dependencyCandidates"))
            fail("change", "this baseline has no dependency alternatives");
        for (const auto &[request, _] : record.at("dependencyCandidates").items())
            names.push_back(request);
    }
    if (names.empty() || names.size() > maximum_choices)
        fail("change", "select between one and 16 frozen dependency alternatives");
    std::set<string> seen;
    for (const auto &name : names) {
        if (!seen.insert(name).second)
            fail("change", "duplicate dependency selection");
        trials.push_back(read_trial(dir, record, base, name));
    }
    return trials;
}

void recheck_dependency(const Path &dir, const Json &record, const Tree &base,
                        const DependencyTrial &candidate) {
    auto current = read_trial(dir, record, base, candidate.request);
    if (current.evidence != candidate.evidence || current.contents != candidate.contents ||
        current.lock != candidate.lock || current.store != candidate.store)
        fail("integrity", "frozen dependency changed during comparison");
}

void check_dependency_trial(const Path &root, const Options &settings, const Json &record,
                            const DependencyTrial &candidate) {
    if (!settings.locked || !settings.offline || settings.allow_tools || !settings.isolated)
        fail("change", "dependency trials require offline locked execution without build tools");
    if (read(local(root, candidate.manifest, "reviewed manifest")) != candidate.contents ||
        read(local(root, "cx.lock", "reviewed lock")) != candidate.lock)
        fail("integrity", "trial manifests or lock changed");
    Project project(root);
    auto resolved = plans(project, settings);
    const auto &plan = resolved.at(0);
    require_static(plan);
    auto cc = compiler_for(plan, settings);
    if (cc.data() != record.at("compiler") ||
        plan.target.id != record.at("plan").at("target").get<string>() ||
        plan.roots != record.at("plan").at("roots").get<Strings>() ||
        candidate.evidence.at("closureId") != hash(packages(plan).dump()))
        fail("integrity", "dependency trial changed its closure, target or compiler");
    update_lock(plan, cc, settings); // locked mode only checks the selected entry.
}

void ReviewInstall::prepare(const Path &root, const DependencyTrial &candidate) {
    verify_store(candidate);
    store = local(root, ".cx/store", "project source store");
    if (store != root / ".cx/store" || fs::is_symlink(store))
        fail("path", "linked project package cache");
    auto scratch = root / ".cx" / ("install-review-" + nonce());
    if (!fs::create_directory(scratch))
        fail("change", "cannot stage dependency promotion");
    try {
        stage_packages(candidate.store, scratch);
        auto pending = scratch / ".cx/store";
        new_store = fs::create_directory(store);
        std::vector<std::pair<Path, string>> staged;
        for (const auto &file : fs::directory_iterator(pending)) {
            auto key = u8(file.path().filename());
            auto dest = store / key;
            if (fs::is_symlink(dest) || !valid_tree(file.path(), key))
                fail("integrity", "changed package while preparing the destination");
            if (fs::exists(dest)) {
                if (!valid_tree(dest, key))
                    fail("integrity", "damaged project package cache " + key);
                continue;
            }
            staged.emplace_back(dest, key);
        }
        added.reserve(staged.size());
        for (auto &item : staged) {
            if (fs::exists(item.first) || fs::is_symlink(item.first))
                fail("stale", "the project source store changed");
            fs::rename(pending / item.second, item.first);
            added.push_back(std::move(item));
        }
        fs::remove_all(scratch);
    } catch (...) {
        std::error_code ignored;
        fs::remove_all(scratch, ignored);
        throw;
    }
}

void ReviewInstall::commit() {
    added.clear();
    new_store = false;
}

ReviewInstall::~ReviewInstall() {
    if (added.empty() && !new_store)
        return;
    try {
        if (fs::is_symlink(store) || fs::is_symlink(store.parent_path()))
            return;
        for (auto &[file, expected] : added) {
            if (valid_tree(file, expected))
                fs::remove_all(file);
        }
        if (new_store && fs::is_empty(store))
            fs::remove(store);
    } catch (const std::exception &e) {
        std::cerr << "cx[rollback] could not restore the package store: " << e.what() << "\n";
    }
}
} // namespace cx
