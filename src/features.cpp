#include "cx.hpp"
#include "feature_catalog.hpp"
#include "native_cxc_profile.hpp"
#include "native_sdk_discovery.hpp"
#include <iostream>
#include "cross.hpp"
#include "wasm.hpp"
#include "parallel.hpp"
#include "inputs.hpp"
#include <sstream>
#include <algorithm>

namespace cx {
namespace {
using feature_catalog::Trial;
using feature_catalog::experiments;
// An expected failure must point at the test program and describe the
// requested rule. A missing compiler, a bad flag or a crash is never proof.
bool rejected_for(const internal::ProcessResult &result, const Strings &diagnostics) {
    if (result.status != 1 || diagnostics.empty())
        return false;
    auto log = result.err + "\n" + result.out;
    if (log.contains("internal compiler error") || log.contains("fatal error:") ||
        log.contains("PLEASE submit a bug report") || log.contains("Stack dump:"))
        return false;
    std::istringstream lines(log);
    string line;
    bool matched = false;
    while (std::getline(lines, line)) {
        const auto pos = line.find(": error: ");
        if (pos == string::npos)
            continue;
        const auto message = line.substr(pos + 9);
        if (!line.starts_with("reject.cpp:") || message.starts_with("#error") ||
            !std::all_of(diagnostics.begin(), diagnostics.end(),
                         [&](const auto &part) { return message.contains(part); }))
            return false;
        matched = true;
    }
    return matched;
}
Json try_feature(const Compiler &cc, const Trial &t, const Path &root, bool fresh,
                 const string &driverHash) {
    Temp scratch;
    const bool modules = !t.consumer.empty();
    Strings common = {"-std=" + t.standard, "-Werror", "-fdiagnostics-color=never"}, libs;
    const bool native = native_cxc_sdk(cc) && cc.native_sdk_discovery.is_object() &&
        cc.native_sdk_discovery.contains("components") &&
        cc.native_sdk_discovery.at("components").contains("freestanding-headers");
    auto native_arguments = [&](Strings& args) {
        cc.runtime_flags(args);
        args.insert(args.end(), {"--target=linux", native_sdk_sysroot_argument(cc.native_sdk_discovery),
            "--sdk-component=freestanding-runtime", "-ffreestanding", "-nostdinc", "-nostdinc++"});
    };
    if (native)
        native_arguments(common);
    wasm_compile(cc, common);
    for (auto &f : t.gcc_flags) {
        if (cc.wasm && f == "-lstdc++exp")
            continue;
        if (f.starts_with("-l") || f == "-pthread")
            libs.push_back(f);
        if (f == "-pthread" || f.starts_with("-Werror=") || (!f.starts_with("-l") && !cc.clang))
            common.push_back(f);
    }
    if (modules && !cc.clang)
        common.emplace_back("-fmodules");
    auto cache = "capability/" +
                 hash(Json::array({"probe-v6", t.name, t.revision, cc.data(), u8(cc.exe),
                                   windows_cross(cc) ? windows_runner_key() : "", driverHash,
                                   host().id, common, libs, t.source, t.consumer, t.reject,
                                   t.diagnostics, env("LC_ALL"), env("LANG"),
                                   env("CPLUS_INCLUDE_PATH"), env("CPATH"), env("LIBRARY_PATH")})
                          .dump());
    if (!root.empty() && !fresh) {
        auto old = load_snapshot(root, cache);
        if (old.is_object() && old.value("status", "") == "pass") {
            bool valid = true;
            for (auto &[filename, digest] : old.at("inputs").items()) {
                if (!fs::is_regular_file(path(filename)) ||
                    file_hash(path(filename)) != digest.get<string>()) {
                    valid = false;
                    break;
                }
            }
            if (valid && old.contains("headers")) {
                for (auto &[filename, digest] : old.at("headers").items())
                    if (!fs::is_regular_file(path(filename)) ||
                        file_hash(path(filename)) != digest.get<string>()) {
                        valid = false;
                        break;
                    }
                old.erase("headers");
            }
            if (valid) {
                old["cached"] = true;
                return old;
            }
        }
    }
    if (t.name == "embed-offset")
        write(scratch.dir / "cx.dat", "abcd");
    Json out = {{"feature", t.name},        {"mode", t.standard},
                {"tested", "compile"},      {"status", "unsupported"},
                {"cached", false},          {"arguments", Json::array()},
                {"checks", Json::array()},  {"evidence", "representative-program"},
                {"inputs", Json::object()}, {"probeId", cache.substr(11)}};
    if (!t.revision.empty())
        out["reference"] = t.revision;
    const auto probe_file = windows_cross(cc)        ? Path("run.exe")
                            : cc.target_root.empty() ? binary("run")
                                                     : Path("run");
    const auto probe_path = scratch.dir / probe_file;
    auto step = [&](const Path &exe, Strings args, const string &label) {
        out["arguments"].push_back(args);
        out["tested"] = label;
        auto program = exe;
        if (cc.wasm && exe == probe_path) {
            Options probe;
            probe.target = cc.wasm->target;
            probe.target_root = cc.target_root;
            probe.timeout = 15;
            auto command = wasm_job(exe, args, probe);
            program = command.first;
            args = std::move(command.second);
            out["execution"] = "wasmtime";
        } else if (windows_cross(cc) && exe == probe_path) {
            out["execution"] = target_runner("windows-x64-gnu");
            if (out["execution"] == "unavailable") {
                out["reason"] = "compiled and linked but no Windows runner is available";
                out["tested"] = "compile+link";
                return false;
            }
            stage_pe_runtime(cc, exe);
            std::tie(program, args) = windows_command(exe, args, {});
        } else if (!cc.target_root.empty() && exe == probe_path) {
            program = cc.target_root / "bin/qemu-aarch64-static";
            args.insert(args.begin(),
                        {"-L", u8(cc.target_root / "usr/aarch64-linux-gnu"), u8(exe)});
            out["execution"] = "qemu-aarch64";
        }
        auto result = run_process(program, args, scratch.dir);
        out["checks"].push_back({{"step", label}, {"exitCode", result.status}});
        if (result.status) {
            out["reason"] = trim(result.err.empty() ? result.out : result.err).substr(0, 3000);
            out["exitCode"] = result.status;
            return false;
        }
        return true;
    };
    bool cacheable = true;
    Json header_inputs = Json::object();
    auto record_inputs = [&](const string &name) {
        auto depfile = scratch.dir / name;
        if (!cacheable || !fs::is_regular_file(depfile)) {
            cacheable = false;
            return;
        }
        auto files = dependencies(depfile, scratch.dir);
        cacheable = !files.empty();
        std::istringstream stream(files);
        string filename;
        while (std::getline(stream, filename)) {
            auto file = path(filename);
            if (file.parent_path() == scratch.dir || header_inputs.contains(filename))
                continue;
            if (!fs::is_regular_file(file)) {
                cacheable = false;
                break;
            }
            header_inputs[filename] = file_hash(file);
        }
    };
    auto compile = [&](bool provider, const string &source) {
        auto name = provider ? "probe.cppm" : "main.cpp";
        write(scratch.dir / name, source + "\n");
        Strings args = common;
        if (modules && cc.clang) {
            if (provider)
                args.insert(args.end(), {"-x", "c++-module", "-fmodule-output=probe.pcm"});
            else
                args.push_back("-fmodule-file=probe=probe.pcm");
        }
        args.insert(args.end(), {"-c", name, "-o", provider ? "probe.o" : "main.o"});
        // Record the headers actually read, including any SDK overlay. GCC
        // module dependency rules are not conventional single-target depfiles.
        bool collect = !root.empty() && !modules;
        if (collect)
            args.insert(args.end(), {"-MD", "-MF", "trial.d", "-MT", "main.o"});
        if (!step(cc.exe, args,
                  provider  ? "compile provider"
                  : modules ? "compile importer"
                            : "compile"))
            return false;
        if (collect)
            record_inputs("trial.d");
        return true;
    };
    if (modules && !compile(true, t.source))
        return out;
    if (!compile(false, modules ? t.consumer : t.source))
        return out;
    Strings link = {"main.o", "-o", u8(probe_file)};
    if (native) {
        native_arguments(link);
        link.insert(link.end(), {"--linker=cxclinker", "-std=" + t.standard});
    }
    if (std::find(common.begin(), common.end(), "-fcontracts") != common.end())
        link.emplace_back("-fcontracts");
    if (modules)
        link.push_back("probe.o");
    link.insert(link.end(), libs.begin(), libs.end());
    wasm_link(cc, link, false);
    if (!step(cc.exe, link, "compile+link"))
        return out;
    if (!step(probe_path, {}, "compile+link+run"))
        return out;
    if (!t.reject.empty()) {
        write(scratch.dir / "reject.cpp", t.reject + "\n");
        auto args = common;
        // Ordinary warnings must not turn an accepted language extension
        // into an apparent rejection. Preserve targeted -Werror=... tests.
        std::erase(args, "-Werror");
        args.insert(args.end(), {"-fsyntax-only", "reject.cpp"});
        if (!root.empty())
            args.insert(args.end(), {"-MD", "-MF", "reject.d", "-MT", "reject.o"});
        out["arguments"].push_back(args);
        auto failure = run_process(cc.exe, args, scratch.dir);
        bool matched = rejected_for(failure, t.diagnostics);
        out["tested"] = "compile+link+run+reject";
        out["checks"].push_back({{"step", "reject invalid program"},
                                 {"exitCode", failure.status},
                                 {"expected", "reject"},
                                 {"matched", matched},
                                 {"diagnostics", t.diagnostics}});
        if (!matched) {
            out["reason"] =
                failure.status == 0
                    ? "compiler accepted the negative example"
                    : "expected rejection for " + join(t.diagnostics, " / ") + ", got: " +
                          trim(failure.err.empty() ? failure.out : failure.err).substr(0, 2500);
            out["exitCode"] = failure.status;
            return out;
        }
        if (!root.empty())
            record_inputs("reject.d");
    }
    out["status"] = "pass";
    if (!root.empty()) {
        auto meta = cc.std_module.parent_path();
        if (!meta.empty() && fs::is_regular_file(meta / "meta"))
            out["inputs"][u8(meta / "meta")] = file_hash(meta / "meta");
        if (!meta.empty() && fs::is_regular_file(meta.parent_path() / "meta"))
            out["inputs"][u8(meta.parent_path() / "meta")] = file_hash(meta.parent_path() / "meta");
        if (cacheable) {
            auto snapshot = out;
            snapshot["headers"] = std::move(header_inputs);
            save_snapshot(root, cache, snapshot);
        }
    }
    return out;
}
Json evidence(const Compiler &cc, const std::set<string> &requirements, const Path &root, bool all,
              int jobs, bool refresh = false) {
    Json entries = Json::array();
    std::vector<const Trial *> selected;
    std::set<string> missing = requirements;
    for (auto &t : experiments()) {
        if (!all && !requirements.contains(t.name))
            continue;
        missing.erase(t.name);
        selected.push_back(&t);
    }
    if (!selected.empty()) {
        auto driver_hash = file_hash(cc.exe);
        std::vector<Json> rows(selected.size());
        // Each probe has a private work directory. Keep JSON order independent of scheduling.
        parallel_for(selected.size(), jobs, [&](size_t i) {
            const auto &trial = *selected[i];
            rows[i] = try_feature(cc, trial, root, refresh, driver_hash);
            rows[i]["required"] = requirements.contains(trial.name);
        });
        for (auto &row : rows)
            entries.push_back(std::move(row));
    }
    for (auto &f : missing)
        entries.push_back({{"feature", f},
                           {"required", true},
                           {"tested", "none"},
                           {"checks", Json::array()},
                           {"cached", false},
                           {"status", "unavailable"},
                           {"reason", "no registered probe for exactly this revision"}});
    return entries;
}
std::set<string> requested(const Plan &plan, bool host_tools = false) {
    std::set<string> features;
    for (auto &[id, n] : plan.nodes) {
        if (plan.target.id != host().id && n.is_host != host_tools)
            continue;
        if (!n.cfg.contains("requires"))
            continue;
        for (auto &[key, enabled] : n.cfg.at("requires").items()) {
            if (enabled.is_boolean() && enabled.get<bool>())
                features.insert(key);
            if (key == "proposals")
                for (auto &p : enabled) {
                    auto name = p.get<string>();
                    bool found = false;
                    for (auto &t : experiments())
                        if (t.revision == name) {
                            features.insert(t.name);
                            found = true;
                        }
                    if (!found)
                        features.insert(name);
                }
        }
    }
    return features;
}
} // namespace
void enforce_features(const Plan &plan, const Compiler &cc, const Options &opt) {
    auto require_for = [&](const Compiler &backend, bool host_tools) {
        auto required = requested(plan, host_tools);
        if (required.empty())
            return;
        auto proofs = evidence(backend, required, plan.root, false, opt.jobs);
        for (auto &p : proofs)
            if (p.at("status") != "pass") {
                auto name = p.at("feature").get<string>();
                fail("capability",
                     name + " " + p.value("reference", "") + " required on " + backend.family +
                         " " + backend.version + " (" + p.value("mode", "unavailable") + " / " +
                         p.at("tested").get<string>() + "): " + p.value("reason", "failed") +
                         "\nRun cx capabilities --compiler " + backend.family + " --json");
            }
        if (opt.command == "build" && verbose)
            std::cerr << "Verified  " << proofs.size() << " required feature probes\n";
    };
    require_for(cc, false);
    if (cc.generator)
        require_for(*cc.generator, true);
}
int capabilities(const Options &opt) {
    if (opt.list_probes) {
        Json probes = Json::array();
        for (const auto &t : experiments()) {
            if (opt.json) {
                Json row = {
                    {"feature", t.name}, {"mode", t.standard}, {"modules", !t.consumer.empty()}};
                row["requiresRejection"] = !t.reject.empty();
                if (!t.revision.empty())
                    row["reference"] = t.revision;
                probes.push_back(std::move(row));
            } else
                std::cout << t.name << "  " << t.standard
                     << (t.revision.empty() ? "" : "  " + t.revision) << "\n";
        }
        if (opt.json)
            std::cout << Json{{"schema", 1},
                         {"command", "capabilities"},
                         {"listed", true},
                         {"probes", probes}}
                        .dump(2)
                 << "\n";
        return 0;
    }
    Path dir = fs::current_path(), root;
    for (;;) {
        if (fs::is_regular_file(dir / "cx.toml")) {
            root = dir;
            break;
        }
        if (dir == dir.root_path())
            break;
        dir = dir.parent_path();
    }
    std::set<string> required;
    // Use the same compiler identity as check/build, including the selected
    // runtime and SDK modules. An explicit override can also probe other drivers.
    auto cc = [&]() -> Compiler {
        if (root.empty())
            return Compiler(opt.compiler, root, opt.target);
        Project p(fs::current_path());
        auto plan = plans(p, opt).at(0);
        required = requested(plan);
        root = p.root;
        if (!opt.compiler.empty()) {
            auto active = opt;
            active.compiler.clear();
            if (opt.compiler != choose_compiler(plan, active))
                return Compiler(opt.compiler, root, opt.target);
        }
        return compiler_for(plan, opt);
    }();
    if (!opt.probes.empty()) {
        const auto &catalog = experiments();
        for (auto &name : opt.probes) {
            bool matched = false;
            for (auto &t : catalog)
                if (name == t.name || (!t.revision.empty() && t.revision == name)) {
                    matched = true;
                    required.insert(t.name);
                }
            if (!matched)
                required.insert(name);
        }
    }
    auto data = evidence(cc, required, root, opt.probes.empty(), opt.jobs, !opt.reuse_probes);
    bool ok = true;
    size_t passed = 0, required_count = 0, unavailable = 0, cached = 0;
    for (auto &item : data) {
        passed += item.at("status") == "pass";
        cached += item.value("cached", false);
        required_count += item.at("required").get<bool>();
        unavailable += item.at("status") == "unavailable";
        if (item.at("required").get<bool>() && item.at("status") != "pass")
            ok = false;
        if (opt.json)
            continue;
        std::cout << item.at("status").get<string>() << "  " << item.at("feature").get<string>() << "  "
             << item.value("mode", "") << "  " << item.at("tested").get<string>()
             << (item.at("required").get<bool>() ? "  required" : "") << "\n";
        if (verbose && item.contains("reason"))
            std::cerr << "    " << item.at("reason").get<string>() << "\n";
    }
    if (opt.json)
        std::cout << Json{{"schema", 1},
                     {"compiler", cc.data()},
                     {"target", opt.target.empty() ? host().id : opt.target},
                     {"probes", data},
                     {"summary",
                      {{"total", data.size()},
                       {"required", required_count},
                       {"passed", passed},
                       {"cached", cached},
                       {"unavailable", unavailable},
                       {"unsupported", data.size() - passed - unavailable}}},
                     {"requiredSatisfied", ok},
                     {"analysis",
                      {{"resolvedCalls", cc.clang},
                       {"constexprTrace", false},
                       {"rejectedOverloads", false},
                       {"replay", "explicit inputs"}}}}
                    .dump(2)
             << "\n";
    return ok ? 0 : 1;
}
} // namespace cx
