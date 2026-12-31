#include "cx.hpp"
#include "native_sources.hpp"
#include "native_language_policy.hpp"
#include "config_patterns.hpp"
#include "pattern_consumers.hpp"
#include "diagnostic_patterns.hpp"
#include "manifest.hpp"
#include "project_model_work.hpp"
#include <cerrno>
#include <optional>
#if defined(__STDC_HOSTED__) && !__STDC_HOSTED__
#include <cx/filesystem_path_native.hpp>
#elif !defined(_WIN32)
#include <sys/stat.h>
#else
#include <windows.h>
#endif
#include <algorithm>

namespace cx {
namespace {
// A real object identity, without timestamps or content hashes. Canonical
// spelling catches missing-path duplicates; actual identity catches
// same-object aliases even when their canonical spellings differ.
std::optional<string> member_identity(const Path& location) {
    project_model_count(&ProjectModelWork::aliasIdentityChecks,1,project_alias_limit,
        "workspace alias identity budget exceeded (4096)");
#if defined(__STDC_HOSTED__) && !__STDC_HOSTED__
    cx_fs_info st{};
    const int error = cx_fs_status(location.c_str(), location.native().size(), true, &st);
    if (error == CX_ENOENT || error == CX_ENOTDIR)
        return std::nullopt;
    if (error)
        fail("workspace", "cannot inspect member identity " + u8(location));
    if (st.type != CX_FS_DIRECTORY)
        fail("workspace", "member location is not a directory: " + u8(location));
    return std::to_string(st.device) + ":" + std::to_string(st.inode);
#elif !defined(_WIN32)
    struct stat st{};
    if(::stat(location.c_str(),&st)!=0) {
        if(errno==ENOENT||errno==ENOTDIR)return std::nullopt;
        fail("workspace","cannot inspect member identity "+u8(location));
    }
    if(!S_ISDIR(st.st_mode))fail("workspace","member location is not a directory: "+u8(location));
    return std::to_string(st.st_dev)+":"+std::to_string(st.st_ino);
#else
    HANDLE h=CreateFileW(location.c_str(),FILE_READ_ATTRIBUTES,FILE_SHARE_READ|FILE_SHARE_WRITE|FILE_SHARE_DELETE,
         nullptr,OPEN_EXISTING,FILE_FLAG_BACKUP_SEMANTICS,nullptr);
    if(h==INVALID_HANDLE_VALUE){
        const auto e=GetLastError();if(e==ERROR_FILE_NOT_FOUND||e==ERROR_PATH_NOT_FOUND)return std::nullopt;
        fail("workspace","cannot inspect member identity "+u8(location));
    }
    BY_HANDLE_FILE_INFORMATION info{};const bool ok=GetFileInformationByHandle(h,&info)!=0;CloseHandle(h);
    if(!ok||!(info.dwFileAttributes&FILE_ATTRIBUTE_DIRECTORY))
        fail("workspace","member location is not an ordinary directory: "+u8(location));
    return std::to_string(info.dwVolumeSerialNumber)+":"+std::to_string(info.nFileIndexHigh)+":"+std::to_string(info.nFileIndexLow);
#endif
}
void check_alias(const string &value) {
    if (!valid_workspace_alias(value))
        fail("alias", "invalid member name: " + value);
}
} // namespace


namespace {
void constrain(Json &cfg, const Json &rule, const string &context) {
    for (auto &[key, value] : rule.items()) {
        if (!cfg.contains(key))
            cfg[key] = value;
        else if (value.is_object() && cfg.at(key).is_object())
            constrain(cfg[key], value, context + "." + key);
        else if (cfg.at(key) != value)
            fail("toml", context + "." + key + " conflicts with a required value " + value.dump());
    }
}
bool enabled(const Json &flags, const string &k) { return flags.value(k, false); }
void check_language(Json &cfg, const Json &rules, int cpp, const string &name,
                    const Json &consumer) {
    auto &required = cfg.at("requires");
    auto &toolchain = cfg.at("toolchain");
    if (cfg.contains("native") && !consumer.is_null() && consumer.value("nativeGraph", false)) {
        const int edition = consumer.at("cpp").get<int>();
        if (cfg.contains("cpp") && cfg.at("cpp") != edition)
            fail("mode", name + ": native module graph members need the same C++ edition");
        cfg["cpp"] = edition;
        if (!native_graph_requirements(required, consumer.at("requires")))
            fail("mode", name + ": explicit native module requirements conflict with its importer");
    }
    if (!toolchain.contains("channel"))
        toolchain["channel"] = "stable";
    auto imply = [&](const string &condition, const string &value) {
        if (!enabled(required, condition))
            return;
        if (!required.value(value, true))
            fail("toml", name + " requires." + condition + " also needs " + value);
        required[value] = true;
    };
    imply("importedAnnotations", "annotations");
    imply("annotations", "reflection");
    int minimum = 0;
    if (required.contains("proposals"))
        for (const auto &item : required.at("proposals")) {
            const auto proposal = item.get<string>();
            auto [edition, switches] = proposal_requirements(proposal);
            minimum = std::max(minimum, edition);
            for (const auto &key : switches) {
                if (!required.value(key, true))
                    fail("toml", proposal + " also needs requires." + key);
                required[key] = true;
            }
        }
    // Only a library that ships its module sources can opt into recompilation.
    // Check constraints before defaulting missing switches to false. An explicit
    // negative requirement must never be silently enabled by an importer.
    if (cfg.contains("consumer-cpp") && cfg.contains("native")) {
        if (!native_consumer_modes(cfg))
            fail("toml", name + ": native consumer-cpp requires a public module library and distinct modes including package.cpp");
    } else if (cfg.contains("consumer-cpp")) {
        const auto &modes = cfg.at("consumer-cpp");
        if (!cfg.contains("cpp") || !cfg.contains("exports"))
            fail("toml", name + ": consumer-cpp needs package.cpp and module exports");
        std::set<int> supported;
        for (const auto &mode : modes)
            if (!supported.insert(mode.get<int>()).second || mode < cfg.at("cpp"))
                fail("toml", name + ": consumer-cpp requires distinct modes at or above package.cpp");
        if (!supported.contains(cfg.at("cpp").get<int>()))
            fail("toml", name + ": consumer-cpp must include package.cpp");
        if (cpp || !consumer.is_null()) {
            int effective = consumer.is_null() ? cpp : consumer.at("cpp").get<int>();
            if (!supported.contains(effective) || (cpp && effective != cpp))
                fail("mode", name + ": C++" + std::to_string(effective) +
                                 " is not supported by consumer-cpp " + modes.dump());
            cfg["cpp"] = effective;
        }
        if (!consumer.is_null()) {
            const auto &requested = consumer.at("requires");
            for (const auto &[key, value] : required.items()) {
                if (key == "proposals") {
                    auto active = requested.value(key, Strings{});
                    for (const auto &item : value)
                        if (std::find(active.begin(), active.end(), item.get<string>()) == active.end())
                            fail("mode", name + " needs proposal " + item.get<string>() +
                                             " enabled by its importer");
                } else if (!requested.contains(key) || requested.at(key) != value)
                    fail("mode", name + " requires." + key + " conflicts with its importer");
            }
            required = requested;
        }
    }
    for (auto k : {"reflection", "annotations", "importedAnnotations", "contracts"})
        if (!required.contains(k))
            required[k] = false;
    if (toolchain.at("channel") == "preview" || enabled(required, "reflection") ||
        enabled(required, "contracts"))
        minimum = std::max(minimum, 26);
    if (cpp)
        constrain(cfg, {{"cpp", cpp}}, name);
    if (!cfg.contains("cpp"))
        cfg["cpp"] = std::max(minimum, rules.value("defaultCpp", 23));
    if (cfg.at("cpp").get<int>() < minimum)
        fail("toml", name + " requires C++" + std::to_string(minimum) + " or later");
    if (rules.contains("allowedCpp")) {
        const auto &allowed = rules.at("allowedCpp");
        if (std::find(allowed.begin(), allowed.end(), cfg.at("cpp")) == allowed.end())
            fail("toml", name + ": C++" + cfg.at("cpp").dump() + " is outside policy.allowed-cpp");
    }
}
} // namespace
Project::Project(const Path &cwd, bool) {
    ProjectModelScope model;
    Path nearest;
    Json first, workspace;
    for (Path p = fs::canonical(cwd);; p = p.parent_path()) {
        project_model_count(&ProjectModelWork::ancestorProbes,1,256,"project ancestor probe budget exceeded (256)");
        // A present malformed or linked manifest is a real failure, not
        // permission to silently choose the next ancestor.
        std::error_code ec;
        const auto status=fs::symlink_status(p/"cx.toml",ec);
        if(ec&&ec!=std::errc::no_such_file_or_directory)
            fail("manifest","cannot inspect "+u8(p/"cx.toml"));
        if(!ec&&fs::exists(status)&&!fs::is_regular_file(status))
            fail("manifest","expected an ordinary manifest file "+u8(p/"cx.toml"));
        if (!ec&&fs::is_regular_file(status)) {
            auto raw = read_manifest(p);
            if (nearest.empty()) {
                nearest = p;
                first = raw;
            }
            if (raw.contains("workspace")) {
                // An independent project below an explicitly excluded directory
                // has its own lock, target directory and package namespace.
                workspace = check_manifest(std::move(raw), p / "cx.toml", true);
                bool excluded = false;
                if (nearest != p)
                    for (const auto &dir : workspace.at("workspace").value("exclude", Strings{})) {
                        auto skip = local(p, dir, "workspace.exclude");
                        if (skip == p)
                            fail("workspace", "exclude cannot name the workspace root");
                        if (nearest == skip || inside(skip, nearest)) {
                            excluded = true;
                            break;
                        }
                    }
                if (!excluded) {
                    root = p;
                    multi = true;
                }
                break;
            }
        }
#ifdef _WIN32
        if (env("CX_WORKER_ISOLATED") == "1" && p == path(env("CX_WORKER_ROOT")))
            break;
#endif
        if (p == p.root_path())
            break;
    }
    if (nearest.empty())
        fail("project", "no cx.toml here or above. Try 'cx new hello' or 'cx run file.cpp'.");
    if (!multi)
        root = nearest;
    if (fs::is_symlink(root / ".cx"))
        fail("path", "project cache must not be a symbolic link");
    if (!multi) {
        auto cfg = check_manifest(first, root / "cx.toml", false);
        current = cfg.at("name").get<string>();
        meta = {{"workspace", {{"default", current}, {"members", {{current, "."}}}}},
                {"sources", Json::object()},
                {"registries", cfg.value("registries", Json::object())},
                {"adapters", cfg.value("adapters", Json::object())},
                {"release", Json::object()},
                {"experiments", Json::array()},
                {"publish", Json::array()}};
        dirs[current] = root;
        project_model_count(&ProjectModelWork::workspaceAliases,1,project_alias_limit,"workspace alias budget exceeded (4096)");
        documents[current] = std::move(cfg);
        return;
    }
    meta = std::move(workspace);
    if (meta.at("workspace").contains("memberPatterns")) {
        auto specification=meta.at("workspace").at("memberPatterns");
        specification["members"]=meta.at("workspace").value("members",Json::object());
        Json discovered;
        try {
            discovered=workspace_pattern_members(root,specification);
        } catch (const ConfigPatternError &error) {
            auto source = error;
            source.field = "workspace.member-patterns." + error.field;
            locate_config_pattern_error(root / "cx.toml", source);
        }
        meta["workspace"]["members"]=discovered.at("members");
    }

    experiments = meta.at("experiments");
    meta["experiments"] = Json::array();
    for (auto &[name, _] : experiments.items())
        meta["experiments"].push_back(name);
    rules = meta.at("policy");
    auto &members = meta.at("workspace").at("members");
    if (!members.is_object() || members.empty())
        fail("workspace", "workspace.members cannot be empty");
    if(members.size()>project_alias_limit||meta.at("sources").size()>project_alias_limit-members.size())
        fail("project-budget","workspace alias budget exceeded (4096)");
    std::map<Path,string> canonical_paths;
    std::map<string,string> physical_paths;
    std::vector<Path> excluded_locations;
    for(const auto& excluded:meta.at("workspace").value("exclude",Strings{}))
        excluded_locations.push_back(local(root,excluded,"workspace.exclude"));
    auto add = [&](const string &key, const Json &p, const string &field) {
        check_alias(key);
        if (dirs.contains(key))
            fail("alias", "duplicate alias " + key + " in workspace.members and sources");
        auto location = local(root, p.get<string>(), field + "." + key);
        for (const auto &skip : excluded_locations) {
            if (skip == root || skip == location || inside(skip, location))
                fail("workspace", "excluded location conflicts with " + field + "." + key);
        }
        const auto identity=member_identity(location);
        if(field=="workspace.members"&&(!identity||fs::is_symlink(location/"cx.toml")||
            !fs::is_regular_file(location/"cx.toml")))
            fail("workspace","workspace member lacks an ordinary cx.toml: "+key);
        const auto [canonical,unique]=canonical_paths.emplace(location,key);
        if(!unique)fail("alias",key+" and "+canonical->second+" refer to the same package");
        if(identity){
            const auto [physical,distinct]=physical_paths.emplace(*identity,key);
            if(!distinct)fail("alias",key+" and "+physical->second+" refer to the same package");
        }
        project_model_count(&ProjectModelWork::workspaceAliases,1,project_alias_limit,"workspace alias budget exceeded (4096)");
        dirs[key] = location;
        if (nearest == location)
            current = key;
    };
    for (const auto &[key, dir] : members.items())
        add(key, dir, "workspace.members");
    for (const auto &[key, dir] : meta.at("sources").items())
        add(key, dir, "sources");
    if (nearest != root && current.empty())
        fail("workspace", u8(nearest) + " is outside the member list in " + u8(root / "cx.toml"));
    if (current.empty())
        current = meta.at("workspace").at("default").get<string>();
    // The nearest raw document was already physically read while finding
    // the root. When it is the selected actual member, validate once and
    // retain it for package evaluation rather than parsing it again.
    if(nearest!=root&&dirs.contains(current)&&dirs.at(current)==nearest)
        documents[current]=check_manifest(first,nearest/"cx.toml",false);
    auto member = [&](const string &key) {
        if (!members.contains(key))
            fail("member", "unknown workspace member '" + key + "'");
    };
    member(meta.at("workspace").at("default"));
    for (const auto &[id, apps] : meta.at("release").items()) {
        machine(id);
        for (const auto &a : apps)
            member(a);
    }
    for (const auto &a : meta.at("publish"))
        member(a);
}

Json Project::package(const string &alias, const Machine &platform, int cpp,
                      const string &experiment, const Strings &features, const Json &consumer) {
    ProjectModelScope model;
    if (!dirs.contains(alias))
        fail("member", "unknown package '" + alias + "' in " + u8(root));
    auto key = Json::array({alias, platform.id, cpp, experiment, features, consumer}).dump();
    if (auto hit = evaluated.find(key); hit != evaluated.end()) {
        ++model.work().packageCacheHits;return hit->second;
    }
    project_model_count(&ProjectModelWork::packageEvaluations,1,16384,"project package evaluation budget exceeded (16384)");
    auto file = dirs.at(alias) / "cx.toml";
    try {
    if (!documents.contains(alias))
        documents[alias] = check_manifest(read_manifest(dirs.at(alias)), file, false);
    else ++model.work().manifestReuses;
    Json cfg = documents.at(alias);
    if (cfg.contains("platform"))
        for (auto &[field, choices] : cfg.at("platform").items()) {
            if (std::find(choices.begin(), choices.end(), platform.data().at(field)) ==
                choices.end())
                fail("target",
                     alias + " does not support " + platform.id + " (platform." + field + ")");
        }
    cfg["platform"] = platform.data();
    if (cfg.contains("target")) {
        auto selected = cfg.at("target");
        cfg.erase("target");
        for (auto &id : {platform.os, platform.id})
            if (selected.contains(id))
                cfg.merge_patch(selected.at(id));
    }
    if (!experiment.empty()) {
        if (!experiments.contains(experiment))
            fail("experiment", "unknown experiment '" + experiment + "'");
        auto extra = experiments.at(experiment);
        if (extra.contains("features")) {
            for (auto &[key, value] : extra.at("features").items())
                if (cfg.contains("features") && cfg.at("features").contains(key))
                    cfg["features"][key] = value;
            extra.erase("features");
        }
        constrain(cfg, extra, alias + ".experiment." + experiment);
    }
    std::set<string> changed;
    for (auto &setting : features) {
        auto sep = setting.find('=');
        auto name = setting.substr(0, sep);
        check_alias(name);
        auto value = sep == string::npos ? "true" : setting.substr(sep + 1);
        if (value != "true" && value != "false")
            fail("feature", "use --feature FLAG or --feature FLAG=false");
        if (!cfg.contains("features") || !cfg.at("features").contains(name))
            fail("feature", alias + " does not declare feature " + name);
        if (!changed.insert(name).second)
            fail("feature", "duplicate feature setting " + name);
        cfg["features"][name] = value == "true";
    }
    if (cfg.contains("feature")) {
        Json additions = Json::object();
        for (auto &[name, overlay] : cfg.at("feature").items()) {
            if (!cfg.contains("features") || !cfg.at("features").contains(name))
                fail("feature", "missing default in [features] for " + name);
            if (enabled(cfg.at("features"), name))
                constrain(additions, overlay, "feature." + name);
        }
        cfg.erase("feature");
        cfg.merge_patch(additions);
    }
    if (cfg.contains("conditional")) {
        Json values={{"target",{{"id",platform.id},{"os",platform.os},{"arch",platform.arch},{"abi",platform.abi}}},
                     {"package",{{"name",cfg.value("name",alias)},{"version",cfg.value("version",string("0.1.0"))}}},
                     {"features",Json::object()}};
        const auto features = cfg.value("features", Json::object());
        for (const auto& [name,value] : features.items())
            values["features"][name]=value.is_string() ? value : Json(value.dump());
        cfg=apply_pattern_overlays(cfg,values,cfg.at("conditional")).at("configuration");
    }
    for (auto k : {"toolchain", "requires", "dependencies", "buildDependencies", "generate"})
        if (!cfg.contains(k))
            cfg[k] = Json::object();
    for (auto k : {"toolchain", "requires", "diagnostics", "safety", "selection"})
        if (rules.contains(k))
            constrain(cfg, Json{{k, rules.at(k)}}, "policy");
    if (rules.contains("target") && rules.at("target").contains(platform.id))
        constrain(cfg, rules.at("target").at(platform.id), "policy.target." + platform.id);
    (void)diagnostic_pattern_policy(cfg, root, file);
    check_language(cfg, rules, cpp, alias, consumer);
    if (cfg.contains("boundary")) {
        if (cfg.contains("native"))
            fail("toml", "a boundary needs a package with a public module");
        auto modules = cfg.value("exports", Strings{});
        for (auto &[label, spec] : cfg.at("boundary").items()) {
            auto module = spec.at("module").get<string>();
            if (std::find(modules.begin(), modules.end(), module) == modules.end())
                fail("toml", "boundary." + label + " needs an exported module");
            for (auto &[id, test] : spec.at("cases").items()) {
                if (test.at("input").size() > spec.at("maxInputBytes").get<size_t>() ||
                    test.at("expected").size() > spec.at("maxOutputBytes").get<size_t>())
                    fail("toml",
                         "boundary." + label + "." + id + " exceeds the declared buffer limit");
                if (test.value("status", "ok") != "ok" && !test.at("expected").empty())
                    fail("toml", "an error cannot return payload bytes");
            }
        }
    }
    if (cfg.contains("tuning")) {
        if (cfg.contains("native"))
            fail("toml", "tuning requires a module package with a benches/ driver");
        for (const auto &[suite, spec] : cfg.at("tuning").items()) {
            auto names = spec.at("backends").get<Strings>();
            std::set<string> unique(names.begin(), names.end());
            if (names.size() != unique.size() ||
                !unique.contains(spec.at("fallback").get<string>()))
                fail("toml",
                     "tuning." + suite + " requires distinct backends and a declared fallback");
            auto limits = rules.value("limits", Json::object());
            for (auto &[name, entry] : spec.at("cases").items()) {
                if (limits.contains("peakExtraBytes") &&
                    entry.at("peakExtraBytes") > limits.at("peakExtraBytes"))
                    fail("toml",
                         "tuning." + suite + "." + name + " exceeds workspace peak-extra-bytes");
                if (entry.at("input").dump().size() > 32768)
                    fail("toml", "tuning." + suite + " input exceeds 32 KiB");
            }
        }
    }
    if (rules.contains("limits") && cfg.contains("scenarios"))
        for (auto &[id, scenario] : cfg.at("scenarios").items())
            if (scenario.contains("budget")) {
                for (auto &[key, maximum] : rules.at("limits").items()) {
                    const auto &budget = scenario.at("budget");
                    if (budget.contains(key) && budget.at(key) > maximum)
                        fail("toml", alias + ".scenarios." + id + ".budget." + key +
                                         " exceeds workspace limit " + maximum.dump());
                }
            }
    if (!cfg.contains("native") && cfg.at("cpp").get<int>() < 23)
        fail("mode", "older language modes are limited to explicit native source sets");
    if (cfg.contains("native") && (cfg.contains("programs") || cfg.contains("default-run")))
        fail("mode", "a native source set uses [native] for its entry");
    // Host dependency declarations are valid in the selected package graph.
    // Actual module generators are still not a native source-set feature.
    if (cfg.contains("native") && !cfg.at("generate").empty())
        fail("mode", "a native source set cannot also declare module generators");
    if (cfg.contains("native") && cfg.contains("exports") && !native_public_module_library(cfg))
        fail("mode", "native exports require a public module library");
    if (cfg.contains("native")) {
        // Native source paths and declared generator outputs share the build's
        // workspace root, including manifests stored under cx-members/.
        for (auto key : {"kind", "sources"})
            if (!cfg.at("native").contains(key))
                fail("toml", alias + ": resolved native." + key + " is required");
        expand_native_patterns(cfg["native"], root);
        const auto &native = cfg.at("native");
        if (native.contains("tests")) {
            if (native.at("kind") != "test" || native.contains("label") ||
                native.contains("arguments") || native.contains("timeout"))
                fail("toml",
                     alias + " requires kind = test and per-case contracts for native.tests");
            std::set<string> labels;
            for (auto &spec : native.at("tests"))
                if (!labels.insert(spec.at("label").get<string>()).second)
                    fail("toml", alias + " has duplicate native test names");
        }
        for (bool release : {false, true}) {
            const auto &list = native_sources(native, release);
            for (auto group : {"perFile", release ? "perFileRelease" : "perFileDev"})
                if (native.contains(group))
                    for (auto &[source, _] : native.at(group).items())
                        if (std::find(list.begin(), list.end(), Json(source)) == list.end())
                            fail("toml",
                                 alias + " has native.per-file settings for an undeclared source " +
                                     source + (release ? " in release" : " in dev"));
        }
    }
    return evaluated[key] = cfg;
    } catch (const ConfigPatternError &error) {
        if (error.diagnostics.is_array() && !error.diagnostics.empty() &&
            error.diagnostics.front().value("source", string{}) != "")
            throw;
        auto source = error;
        if (source.field.starts_with("overlays["))
            source.field.replace(0, string("overlays").size(), "conditional");
        if (source.field.starts_with("native.sourcesRelease[") ||
            source.field.starts_with("native.sourcesRelease."))
            source.field.replace(0, string("native.sourcesRelease").size(), "native.sources-release");
        locate_config_pattern_error(file, source);
    }
}
} // namespace cx
