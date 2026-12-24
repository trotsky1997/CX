// SPDX-License-Identifier: Apache-2.0
#include "evidence_scope.hpp"
#include "cps_consumer.hpp"
#include "inputs.hpp"
#include "manifest.hpp"
#include <algorithm>
#include <deque>

namespace cx {
namespace {
constexpr size_t max_files = 80000;
constexpr uintmax_t max_bytes = 2ull << 30;
constexpr auto format = "cx-workspace-inputs/1";
bool digest(const string &value) {
    return value.size() == 64 && value.find_first_not_of("0123456789abcdef") == string::npos;
}

// Files in an evidence row are not trusted paths. Check each component
// before inspecting a file, including Windows junctions and dangling links.
Path checked(const Path &root, const string &key) {
    Path result = root;
    auto rel = path(key);
    if (rel.empty() || rel.has_root_path() || u8(rel) != key ||
        key.find_first_of("\n\r\\:") != string::npos)
        fail("evidence", "invalid relative file in recorded inputs");
    for (const auto &part : rel) {
        if (part.empty() || part == "." || part == "..")
            fail("evidence", "invalid component in recorded inputs");
        result /= part;
        if (fs::is_symlink(result))
            fail("evidence", "link in recorded inputs");
    }
    return local(root, key, "recorded input");
}

Json bundle(Json files, const string &names, size_t external, bool complete, bool fallback) {
    return {{"format", format},           {"files", std::move(files)}, {"nameSet", names},
            {"externalInputs", external}, {"complete", complete},      {"fallback", fallback}};
}
bool source_name(const Path &file) {
    static const std::set<string> extensions = {".cpp", ".cpp2", ".cppm", ".cc",  ".cxx", ".ixx",
                                                ".mpp", ".c",    ".h",    ".hpp", ".hh",  ".hxx",
                                                ".h2",  ".ipp",  ".inc",  ".inl", ".cu",  ".cuh"};
    auto name = u8(file.filename());
    return extensions.contains(u8(file.extension())) || name == "cx.lock" ||
           name == "cx.dispatch.lock" || (name.starts_with("cx.") && name.ends_with(".toml"));
}
} // namespace

EvidenceInputs::EvidenceInputs(const Plan &plan, const Options &opt)
    : root(plan.root), root_prefix(u8(plan.root / "")) {
    if (!root_prefix.ends_with('/'))
        root_prefix += '/';
    try {
        std::set<Path> folders{root};
        declared(root / "cx.lock");
        declared(root / "cx.dispatch.lock");
        for (const auto &[id, node] : plan.nodes) {
            if (installed_cps(node)) {
                ++external;
                complete = false;
                continue;
            }
            if (!node.registry.is_null())
                continue;
            folders.insert(node.dir);
            auto inputs = [&](const Json &spec, const Path &base) {
                for (const auto &name : spec.value("inputs", Strings{}))
                    declared(local(base, name, "declared input"));
            };
            for (const auto &[key, gen] : node.cfg.at("generate").items())
                inputs(gen, node.dir);
            if (opt.command == "test" && node.cfg.contains("scenarios"))
                for (const auto &[key, scenario] : node.cfg.at("scenarios").items())
                    inputs(scenario, node.dir);
            if (node.cfg.contains("native") && node.cfg.at("native").contains("generateHeader")) {
                const auto &gen = node.cfg.at("native").at("generateHeader");
                declared(local(root, gen.at("script"), "generator"));
                inputs(gen, root);
            }
        }
        for (const auto &folder : folders)
            if (fs::is_regular_file(folder / "cx.toml"))
                for (const auto &file : manifest_files(folder))
                    declared(file);
    } catch (const std::exception &) {
        // A missing optional diagnostic input cannot invalidate a successful
        // build. The read-only service must decline to certify the snapshot.
        complete = false;
    }
}

void EvidenceInputs::remember(const string &name, const string &sha) {
    if (!name.starts_with(root_prefix)) {
        ++external;
        return;
    }
    auto key = name.substr(root_prefix.size());
    if (key.starts_with(".cx/") && !key.starts_with(".cx/store/"))
        return; // Generated products and compiler scratch data are not sources.
    if (key.empty() || key.starts_with(".git/") || !digest(sha) ||
        key.find_first_of("\n\r") != string::npos || files.size() >= max_files) {
        complete = false;
        return;
    }
    auto [it, inserted] = files.emplace(key, sha);
    if (!inserted && it.value() != sha)
        complete = false;
}

void EvidenceInputs::declared(const Path &file) {
    if (fs::is_regular_file(file)) {
        if (fs::is_symlink(file) || fs::file_size(file) > max_bytes) {
            complete = false;
            return;
        }
        remember(u8(file), file_hash(file));
    }
}

void EvidenceInputs::include(Inputs &state) {
    if (!state.observed_complete.load(std::memory_order_relaxed))
        complete = false;
    if (!names.empty() && names != state.all_names)
        complete = false;
    names = state.all_names;
    for (auto &part : state.parts) {
        std::scoped_lock lock(part.lock);
        for (const auto &[name, sha] : part.digests)
            remember(name, sha);
    }
}

void EvidenceInputs::record(Inputs &state, const Options &opt, Json &summary, Json *observed) {
    include(state);
    // The native compiler consumes generated C++, so its depfile cannot name
    // the original Cpp2 inputs. Preserve their observations from this build's
    // actual translation, including nested .h2 files, for cached freshness.
    for (const auto &unit : summary.at("units"))
        if (unit.contains("generatedSource")) {
            remember(unit.at("source"), unit.at("sourceSha256"));
            for (const auto &input : unit.at("frontend").at("inputs"))
                remember(input.at("source"), input.at("sourceSha256"));
        }
    auto record = bundle(std::move(files), names, external, complete, false);
    if (observed)
        *observed = record;
    summary["sourceInputId"] = hash(record.dump());
    summary["recordedInputs"] = std::move(record);
    record_build(root, opt, summary);
    summary.erase("recordedInputs");
}

void derived_evidence(const Path &root, const string &key, Json &report, const string &input_id,
                      Json inputs) {
    if (!input_id.empty()) {
        // Bind each derived report to its own immutable set of observations.
        // Another command may have replaced the latest build already.
        auto build = load_snapshot(root, "build");
        if (build.is_object() && build.value("sourceInputId", "") == input_id &&
            build.contains("recordedInputs") && hash(build.at("recordedInputs").dump()) == input_id)
            inputs = std::move(build["recordedInputs"]);
    }
    if (inputs.is_object()) {
        report["sourceInputId"] = hash(inputs.dump());
        report["recordedInputs"] = std::move(inputs);
    }
    save_snapshot(root, key, report);
    report.erase("recordedInputs");
}

// A failed compiler invocation does not replace the successful build graph.
// Capture a bounded source-only baseline before checking, and mark it as
// incomplete because a failure may have prevented dependency discovery.
Json diagnostic_inputs(const Path &root) {
    Json files = Json::object();
    string names;
    uintmax_t bytes = 0;
    try {
        bool complete = true;
        names = project_names_readonly(root, complete);
        for (auto it = fs::recursive_directory_iterator(root);
             it != fs::recursive_directory_iterator(); ++it) {
            const auto &file = it->path();
            if (file.filename() == ".git" || file.filename() == ".cx" || fs::is_symlink(file)) {
                it.disable_recursion_pending();
                continue;
            }
            if (!source_name(file) || !it->is_regular_file())
                continue;
            if (files.size() >= max_files || it->file_size() > max_bytes - bytes)
                break;
            bytes += it->file_size();
            files[u8(file.lexically_relative(root))] = file_hash(file);
        }
    } catch (const std::exception &) {
        // Preserve whatever could be inspected. Never label a partial result current.
    }
    return bundle(std::move(files), names, 0, false, true);
}

Json evidence_freshness(const Path &root, const Json &record, const Json &legacy) {
    const bool old = !record.contains("recordedInputs");
    const auto &observed = old ? legacy : record.at("recordedInputs");
    bool complete = !old, names_changed = false;
    Strings changed, unknown, missing;
    size_t checked_files = 0, external = 0;
    uintmax_t bytes = 0;
    if (!old) {
        if (!observed.is_object() || observed.value("format", "") != format ||
            hash(observed.dump()) != record.value("sourceInputId", "") ||
            !observed.at("files").is_object() || !digest(observed.at("nameSet")))
            fail("evidence", "the local workspace evidence is incomplete or damaged");
        complete = observed.at("complete");
        external = observed.at("externalInputs");
        try {
            bool readable = false;
            auto now = project_names_readonly(root, readable);
            if (readable)
                names_changed = observed.at("nameSet") != now;
            else {
                complete = false;
                unknown.emplace_back("<workspace-names>");
            }
        } catch (const std::exception &) {
            complete = false;
            unknown.emplace_back("<workspace-names>");
        }
    }
    const auto &files = old ? legacy : observed.at("files");
    if (files.size() > max_files)
        fail("evidence", "too many recorded workspace inputs");
    for (const auto &[name, sha] : files.items()) {
        string key = name;
        try {
            if (old && path(name).is_absolute()) {
                auto rel = path(name).lexically_relative(root);
                if (rel.empty() || *rel.begin() == "..") {
                    ++external;
                    continue;
                }
                key = u8(rel);
            }
            if (!sha.is_string() || !digest(sha.get_ref<const string &>()) ||
                key.starts_with(".git/") ||
                (key.starts_with(".cx/") && !key.starts_with(".cx/store/")))
                fail("evidence", "unexpected recorded file");
            auto file = checked(root, key);
            if (!fs::exists(file)) {
                ++checked_files;
                changed.push_back(key);
                missing.push_back(key);
                continue;
            }
            if (!fs::is_regular_file(file) || fs::file_size(file) > max_bytes - bytes)
                fail("evidence", "cannot check this input");
            bytes += fs::file_size(file);
            auto actual = file_hash(file);
            ++checked_files;
            if (sha != actual)
                changed.push_back(key);
        } catch (const std::exception &) {
            complete = false;
            unknown.push_back(key);
        }
    }
    auto status = (!changed.empty() || names_changed) ? "stale"
                  : old ? (checked_files ? "recorded-sources-match" : "unchecked")
                  : !complete || !checked_files ? "incomplete"
                                                : "recorded-inputs-match";
    Json result = {
        {"status", status},
        {"checked", checked_files},
        {"changed", changed},
        {"missing", missing},
        {"nameSetChanged", names_changed},
        {"unverified", unknown},
        {"externalInputs", external},
        {"scope",
         old ? "Legacy record. Only recorded main files were checked."
             : "Recorded local source and header contents, declarations and workspace names. "
               "Compiler, external files and execution conditions were not checked."}};
    if (!old) {
        result["sourceInputId"] = record.at("sourceInputId");
        if (observed.at("fallback").get<bool>())
            result["scope"] = "Local declarations and source files before a failed or incomplete "
                              "check. No complete dependency graph is available.";
    }
    return result;
}

// Use the identical graph walker for a fresh CLI query and a read-only
// project-service request. Preserve which package edge introduced each user.
Json graph_rows(const Path &root, const Json &summary, const string &kind, const string &name) {
    const auto &plan = summary.at("plan");
    const auto &packages = plan.at("packages");
    const auto &units = summary.at("units");
    std::set<string> modules{name};
    std::map<string, Strings> paths;
    std::map<string, string> reasons;
    std::deque<string> queue;
    auto seed = [&](const string &id, const string &why) {
        if (!packages.contains(id) || paths.contains(id))
            return;
        paths[id] = {id};
        reasons[id] = why;
        queue.push_back(id);
    };
    seed(name, "package");
    for (const auto &u : units) {
        auto source = path(u.at("source").get<string>());
        if (u.at("module") == name || u.at("label") == name || u.at("source") == name ||
            u8(source.lexically_relative(root)) == name) {
            auto module = u.at("module").get<string>();
            if (!module.empty())
                modules.insert(module);
            seed(u.at("package"), "source-or-module");
        }
    }
    bool found_owner = !paths.empty();
    Json rows = Json::array();
    std::set<string> emitted;
    std::map<string, std::set<string>> tests, labels;
    for (const auto &u : units) {
        auto owner = u.at("package").get<string>();
        auto label = u.at("label").get<string>();
        labels[owner].insert(label);
        auto test = u.value("test", "");
        if (!test.empty())
            tests[owner].insert(test);
        auto imports = u.at("imports").get<Strings>();
        Strings matched;
        for (const auto &module : imports)
            if (modules.contains(module))
                matched.push_back(module);
        if (matched.empty())
            continue;
        if (kind == "importers") {
            if (emitted.insert(Json::array({owner, label, matched}).dump()).second)
                rows.push_back({{"package", owner},
                                {"label", label},
                                {"imports", imports},
                                {"matched", matched}});
        } else if (!found_owner)
            seed(owner, "imports");
    }
    if (kind == "importers")
        return rows;
    std::map<string, std::vector<std::pair<string, string>>> users;
    for (auto &[id, package] : packages.items())
        for (auto field :
             {"dependencies", "buildDependencies", "devDependencies", "privateDependencies"})
            for (const auto &dep : package.value(field, Strings{}))
                users[dep].emplace_back(id, field);
    while (!queue.empty()) {
        auto id = queue.front();
        queue.pop_front();
        for (const auto &[parent, edge] : users[id]) {
            if (paths.contains(parent))
                continue;
            paths[parent] = paths.at(id);
            paths[parent].push_back(parent);
            reasons[parent] = edge;
            queue.push_back(parent);
        }
    }
    for (const auto &id : plan.at("order").get<Strings>()) {
        if (!paths.contains(id))
            continue;
        const auto &pkg = packages.at(id);
        const auto &cfg = pkg.at("config");
        Strings scenarios;
        if (cfg.contains("scenarios"))
            for (auto &[key, _] : cfg.at("scenarios").items())
                scenarios.push_back(key);
        rows.push_back({{"package", id},
                        {"role", pkg.at("role")},
                        {"scenarios", scenarios},
                        {"path", paths.at(id)},
                        {"reason", reasons.at(id)},
                        {"units", labels[id]},
                        {"tests", tests[id]}});
    }
    return rows;
}
} // namespace cx
