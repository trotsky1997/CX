#include "runner.hpp"
#include <iostream>
#include "project_execution_context.hpp"
#include "child.hpp"
#include "native_api_service.hpp"
#include "cx_test_runner.hpp"
#include "pattern_consumers.hpp"
#include "evidence_scope.hpp"
#include "sandbox_paths.hpp"
#include "cross.hpp"
#include "output.hpp"
#include "sdk.hpp"
#include "wasm.hpp"
#include "cxdap.hpp"
#include "../support/cx/criteria.hpp"
#include <cmath>
#include <fstream>
#include <algorithm>
#include <chrono>
#include <numeric>
#include <sstream>

namespace cx {
std::pair<Path, Strings> job_command(const Path &exe, const Strings &args, const Path &cwd,
                                     const Options &opt, const Path &session) {
    if (!opt.target_root.empty() && wasm_target(opt.target)) {
        if (!session.empty())
            fail("wasm", "a Wasm guest cannot use native development sessions");
        return wasm_job(exe, args, opt);
    }
    Path runner = exe;
    Strings command = args;
    if (!opt.target_root.empty() && windows_cross(opt.target)) {
        if (!session.empty())
            fail("target", "Windows cross execution cannot join a Linux development session");
        std::tie(runner, command) = windows_command(exe, args, opt);
    } else if (!opt.target_root.empty()) {
        runner = opt.target_root / "bin/qemu-aarch64-static";
        command.insert(command.begin(),
                       {"-L", u8(opt.target_root / "usr/aarch64-linux-gnu"), u8(exe)});
    }
#ifdef _WIN32
    (void)cwd;
    if (opt.isolated || opt.timeout > 0 || !session.empty()) {
        command.insert(command.begin(),
                       {"__winjob", std::to_string(opt.timeout), opt.isolated ? "box" : "host",
                        session.empty() ? string("-") : u8(session), u8(runner)});
        if (opt.isolated && !opt.input_hashes.empty()) {
            command[2] = "inputs";
            command.insert(command.begin() + 5, opt.input_hashes.dump());
        }
        runner = this_exe();
    }
#else
    if (opt.isolated) {
        auto program = runner;
        runner = tool("bwrap");
        Strings box = {"--die-with-parent",
                       "--unshare-net",
                       "--unshare-pid",
                       "--ro-bind",
                       "/",
                       "/",
                       "--proc",
                       "/proc",
                       "--dev",
                       "/dev",
                       "--clearenv",
                       "--setenv",
                       "PATH",
                       "/usr/bin:/bin",
                       "--setenv",
                       "LC_ALL",
                       "C.UTF-8",
                       "--chdir",
                       u8(cwd)};
        mount_workspace_tmpfs(box, {cwd, exe.parent_path(), opt.target_root});
        if (!session.empty())
            box.insert(box.end(),
                       {"--bind", u8(session), u8(session), "--setenv", "CX_DEV_DIR", u8(session)});
        box.insert(box.end(), {"--", u8(program)});
        box.insert(box.end(), command.begin(), command.end());
        command = std::move(box);
    } else if (!session.empty()) {
        command.insert(command.begin(), {"CX_DEV_DIR=" + u8(session), u8(runner)});
        runner = tool("env");
    }
    if (opt.timeout > 0) {
        command.insert(command.begin(),
                       {"--kill-after=2s", std::to_string(opt.timeout) + "s", u8(runner)});
        runner = tool("timeout");
    }
#endif
    return {runner, command};
}
internal::ProcessResult run_job(const Path &exe, const Strings &args, const Path &cwd,
                                const Options &opt, bool capture) {
    auto [runner, command] = job_command(exe, args, cwd, opt);
    return run_process(runner, command, cwd, capture);
}
string case_directory(const Options &o) {
    if (o.command == "bench" || o.command == "tune")
        return "benches";
    if (o.command == "fuzz")
        return "fuzz";
    if (o.command == "doc" && o.doc_test)
        return "examples";
    if (o.command == "test" || o.command == "coverage" || o.command == "compare")
        return "tests";
    return {};
}
int launch(const Path &app, const Options &opt, const Path &root, const Json &summary) {
    if (opt.command == "debug") {
        if (!opt.target_root.empty())
            fail("target", "native debugging needs a matching local target");
        if (opt.debug_backend.empty() || opt.debug_backend == "cxdbg")
            return debug::cxdbg_cli(app, opt.passthrough, root);
        if (opt.debug_backend != "gdb" && opt.debug_backend != "lldb")
            fail("debug", "unknown debugger; choose cxdbg, gdb or lldb");
        Strings args = opt.debug_backend == "gdb" ? Strings{"-nx", "--args", u8(app)} : Strings{"--", u8(app)};
        args.insert(args.end(), opt.passthrough.begin(), opt.passthrough.end());
        return run_process(tool(opt.debug_backend), args, fs::current_path(), false).status;
    }
    bool profile = opt.command == "profile";
    Path cwd = compiled_run_directory(opt, fs::current_path());
    if (profile) {
        if (opt.isolated)
            fail("profile", "the profiling runtime needs a writable output directory");
        cwd = local(root, ".cx/profile", "profile");
        fs::create_directories(cwd);
        if (fs::exists(cwd / "gmon.out"))
            fs::remove(cwd / "gmon.out");
    }
    auto [program, args] = job_command(app, opt.passthrough, cwd, opt);
    auto start = std::chrono::steady_clock::now();
    Json worker_report;
    auto execution = opt.api_service
        ? native_api_service_process(app,program,args,cwd,opt,{},&worker_report)
        : opt.json ? run_capture(program, args, cwd) : run_process(program, args, cwd, false);
    auto ms =
        std::chrono::duration<double, std::milli>(std::chrono::steady_clock::now() - start).count();
    Json result;
    if (opt.json) {
        result = process_event(opt, execution, ms);
        result["executable"] = u8(app);
        result["projectRoot"] = u8(root);
        result["workingDirectory"] = u8(cwd);
        result["programSha256"] = file_hash(app);
        if (summary.contains("programs") && summary.at("programs").size() == 1)
            result["program"] = summary.at("programs").begin().value();
        result["compiler"] = summary.at("compiler");
        if (summary.contains("nativeApi")) result["nativeApi"] = summary.at("nativeApi");
        if(summary.contains("incremental"))result["incremental"]=summary.at("incremental");
        if(summary.contains("nativeSdkModule")) {
            for(const char* key:{"nativeSdkModule","nativeModuleImport","moduleImportMode","outputs","units"})
                result[key]=summary.at(key);
        } else if(summary.contains("nativeModuleProviders")) {
            for(const char* key:{"nativeModuleProviders","nativeModuleImport","moduleImportMode","outputs","units","packageActionGraph"})
                result[key]=summary.at(key);
            if(summary.contains("nativeModuleBatch"))result["nativeModuleBatch"]=summary.at("nativeModuleBatch");
        } else if (summary.contains("nativeModuleImport")) {
            result["nativeModuleProvider"]=summary.at("nativeModuleProvider");
            result["nativeModuleImport"]=summary.at("nativeModuleImport");
            result["moduleImportMode"]=summary.at("moduleImportMode");
            result["outputs"]=summary.at("outputs");
        }
        if(summary.contains("nativePackageMode")) {
            for(const char* field:{"nativePackageMode","nativeSchedule","packageActionGraph","packageObjects","units","outputs"})
                result[field]=summary.at(field);
        }
        if(summary.contains("nativeCps"))result["nativeCps"]=summary.at("nativeCps");
        if(summary.contains("nativeOwnership")) {
            result["nativeOwnership"]=summary.at("nativeOwnership");
            result["outputs"]=summary.at("outputs");
            if(summary.contains("nativeStrictModuleProgram"))
                for(const char* key:{"nativeStrictModuleProgram","nativeModuleGraph","moduleImportMode","packageActionGraph","units"})
                    result[key]=summary.at(key);
        }
        if(opt.api_service){
            result["nativeApiService"]=native_api_service_report(*opt.api_service);
            if (!worker_report.is_null()) result["nativeApiService"]["workerGroup"]=std::move(worker_report);
        }
        result["build"] = {{"compiled", summary.at("compiled")},
                           {"cached", summary.at("cached")},
                           {"linkDetails", summary.value("linkDetails", Json::object())},
                           {"timings", summary.at("timings")}};
    }
    if (profile && !execution.status) {
        auto report =
            invoke(opt.target_root.empty() ? tool("gprof")
                                           : opt.target_root / "bin/aarch64-linux-gnu-gprof",
                   {"--brief", u8(app), "gmon.out"}, cwd, "gprof");
        write(cwd / "report.txt", report);
        if (opt.json)
            result["profile"] = {
                {"tool", "gprof"}, {"text", report}, {"path", u8(cwd / "report.txt")}};
        else
            std::cout << report;
    }
    if (opt.json)
        std::cout << json_text(result);
    return execution.status;
}

Strings matching_modules(const Options &opt, const std::set<string> &reachable) {
    Strings matched;
    for (const auto &name : opt.modules)
        if (reachable.contains(name))
            matched.push_back(name);
    return matched;
}

Suite::Suite(const Plan &p, const Options &o, const Compiler &c) : plan(p), opt(o) {
    if (opt.command != "test" && opt.command != "compare")
        return;
    measurement = {{"compiler", c.data()},
                   {"host", host().id},
                   {"target", plan.target.id},
                   {"execution", target_runner(opt.target)},
                   {"sdk", active_sdk()},
                   {"release", opt.release},
                   {"asan", opt.asan},
                   {"ubsan", opt.ubsan},
                   {"tsan", opt.tsan},
                   {"sandbox", opt.isolated},
                   {"experiment", opt.experiment},
                   {"preview", opt.channel_preview},
                   {"features", opt.features}};
    if (windows_cross(c))
        measurement["windowsRunner"] = windows_runner_key();
    if (opt.baseline.empty())
        return;
    if (opt.save == opt.baseline)
        fail("baseline", "choose another name to save the comparison");
    baseline = load_snapshot(plan.root, "tests/" + opt.baseline);
    if (!baseline.is_object() || baseline.value("command", "") != "test" ||
        baseline.value("failed", 1) != 0 || !baseline.contains("cases") ||
        !baseline.at("cases").is_object())
        fail("baseline", "no successful test evidence named " + opt.baseline +
                             ". Run cx test --save " + opt.baseline);
    if (!opt.modules.empty() && !baseline.contains("imports"))
        fail("baseline", "the baseline has no import graph; save newer test evidence");
    if (baseline.value("measurement", Json(nullptr)) != measurement)
        fail("baseline", "incompatible test target, compiler, SDK or execution profile");
}

namespace {
template <class Visit>
void test_cases(const Node &node, const string &label, const Options &opt, Visit one) {
    if (node.cfg.contains("native")) {
        one("", node.cfg.at("native").value("arguments", Strings{}), node.cfg.at("native"));
        return;
    }
    if (case_directory(opt) != "tests" || !node.cfg.contains("scenarios") ||
        !node.cfg.at("scenarios").contains(label)) {
        one("", {}, Json::object());
        return;
    }
    const auto &spec = node.cfg.at("scenarios").at(label);
    string entry = spec.at("entry");
    if (spec.contains("cases"))
        for (const auto &[name, sample] : spec.at("cases").items()) {
            Json contract = {{"entry", entry}, {"case", sample}};
            for (auto field : {"budget", "tags", "inputs"})
                if (spec.contains(field))
                    contract[field] = spec.at(field);
            one(name, {name, sample.dump(-1, ' ', true), entry}, contract);
        }
    if (spec.contains("sample"))
        one("sample", {"sample", spec.at("sample").dump(-1, ' ', true), entry}, spec);
}

bool pattern_selected(const Node& node,const string& id,const string& label,const Strings& tags,const string& source={}) {
    const auto selection=node.cfg.value("selection",Json::object());
    if (!selection.contains("tests")) return true;
    const auto& rules=selection.at("tests");
    // Source origin may not be available in the early build-pruning pass.
    if (rules.value("field",string("id"))=="file" && source.empty()) return true;
    Json record={{"id",id},{"name",label},{"package",node.alias},{"tags",tags}};
    if (!source.empty()) record["file"]=source;
    const auto result=select_test_patterns(Json::array({record}),rules);
    return !result.at("selected").empty();
}

string exclusion(const Options &opt, const string &id, const Strings &tags,
                 const Strings &matched) {
    if (opt.command == "test" && !opt.modules.empty() && matched.empty())
        return "excluded by module";
    if (opt.command == "test" && !opt.label.empty() && id != opt.label)
        return "excluded by case identifier";
    if (!opt.filter.empty() && !id.contains(opt.filter))
        return "excluded by name";
    if (!opt.tag.empty() && std::find(tags.begin(), tags.end(), opt.tag) == tags.end())
        return "excluded by tag";
    return {};
}
} // namespace

bool selected_test(const Node &node, const string &label, const Options &opt,
                   const std::set<string> &reachable) {
    auto matched = matching_modules(opt, reachable);
    bool selected = false;
    test_cases(node, label, opt, [&](const string &name, const Strings &, const Json &contract) {
        auto id = node.alias + "/" + label + (name.empty() ? "" : "/" + name);
        if (exclusion(opt, id, contract.value("tags", Strings{}), matched).empty() &&
            pattern_selected(node,id,label,contract.value("tags",Strings{})))
            selected = true;
    });
    return selected;
}

void Suite::run_native(const Node &node, const Path &exe, const string &key) {
    const auto &native = node.cfg.at("native");
    if (native.contains("tests")) {
        for (const auto &test : native.at("tests")) {
            auto instance = node;
            instance.cfg["native"].update(test);
            instance.dir = native_test_execution_directory(plan, instance);
            run(instance, test.at("label"), exe, key);
        }
    } else {
        auto instance=node;
        instance.dir=native_test_execution_directory(plan, instance);
        run(instance, native.value("label", node.alias), exe, key);
    }
}

void Suite::run(const Node &node, const string &label, const Path &exe, const string &key,
                const TestImports &scope) {
    if (node.cfg.contains("native") && cx_test_target(node.cfg.at("native")).enabled) {
        if (opt.command != "test") fail("test-runner", "the native cx-test adapter currently requires cx test");
        run_cx_test(node, label, exe, key, scope);
        return;
    }
    auto one = [&](const string &name, const Strings &args, const Json &contract) {
        auto id = node.alias + "/" + label + (name.empty() ? "" : "/" + name);
        auto tags = contract.value("tags", Strings{});
        auto &decision = selection[id];
        auto matched = matching_modules(opt, scope.reachable);
        if (opt.command == "test")
            imports[id] = {{"source", scope.source},
                           {"direct", scope.direct},
                           {"reachable", scope.reachable},
                           {"matched", matched}};
        auto reason = exclusion(opt, id, tags, matched);
        if (reason.empty() && !pattern_selected(node,id,label,tags,scope.source))
            reason="excluded by manifest pattern";
        if (!reason.empty()) {
            decision = reason;
            return;
        }
        // Runner-only options are a contract of an actually selected case,
        // not of every unrelated member in a mixed workspace.
        if (opt.command == "test" && opt.repeat)
            fail("test-runner", "cx test --repeat requires an explicitly configured native cx-test target");
        if (opt.command == "test" && (!opt.test_seed.empty() || opt.test_max_invocations))
            fail("test-runner", "cx test --seed/--max-invocations require an explicitly configured native cx-test target");
        if (list_tests(opt)) {
            decision = "selected";
            results[id] = {{"tags", tags},
                           {"inputs", contract.value("inputs", Strings{})},
                           {"arguments", args},
                           {"entry", contract.value("entry", "")},
                           {"workingDirectory", u8(node.dir)}};
            return;
        }
        if (exe.empty())
            fail("test", "missing executable for selected case " + id);
        Json sources = Json::object();
        for (auto &relative : contract.value("inputs", Strings{})) {
            auto file = local(node.dir, relative, "test input");
            if (!fs::is_regular_file(file))
                fail("test", "missing case input " + relative);
            sources[relative] = file_hash(file);
        }
        auto inputs = Json::array(
            {key, id, args, contract, opt.timeout, opt.isolated, sources, host().id, measurement});
        Json binary_bytes;
        if (contract.contains("budget") && contract.at("budget").contains("testBinaryBytes")) {
            std::error_code ec;
            auto size = fs::file_size(exe, ec);
            if (!ec)
                binary_bytes = size;
            inputs.push_back(binary_bytes);
        }
        string identity = hash(inputs.dump());
        decision = opt.affected ? "executable or declared inputs changed, or no earlier pass"
                   : opt.modules.empty() ? "full selection"
                                         : "matched module import";
        bool relative =
            contract.contains("budget") && contract.at("budget").contains("peakIncreaseBytes");
        // A plain executable or a native test may observe undeclared files,
        // environment variables and dlopen dependencies on every invocation.
        // Only case-driven contracts with identified inputs are eligible.
        bool bounded = opt.wasi_dirs.empty() && opt.wasi_env.empty() && !opt.wasm_fuel &&
                       !opt.wasm_memory && opt.wasm_invoke.empty() && contract.contains("entry") &&
                       (contract.contains("sample") || contract.contains("case")) &&
                       !node.cfg.contains("native");
        if (opt.affected && !bounded)
            decision = "rerun: unbounded inputs or dynamic dependencies";
        if (opt.affected && bounded && !opt.force && !relative && !baseline.is_object()) {
            auto last = load_snapshot(plan.root, "case/" + id);
            if (last.is_object() && last.value("status", 1) == 0 &&
                last.value("identity", "") == identity) {
                ++skipped;
                decision = "unchanged executable and declared inputs previously passed";
                results[id] = last;
                std::cerr << "    SKIP  " << id << " (same executable and recorded inputs)\n";
                return;
            }
        }
        Json row = {
            {"identity", identity}, {"contract", contract}, {"arguments", args}, {"status", 0}};
        row["workingDirectory"] = u8(node.dir);
        row["programId"] = key;
        row["contractId"] = hash(contract.dump());
        row["inputs"] = sources;
        auto actual_args = args;
        if (opt.command == "fuzz") {
            auto out = local(plan.root, ".cx/fuzz/" + hash(id).substr(0, 16), "fuzz outputs");
            fs::create_directories(out / "corpus");
            row["fuzz"] = {{"seed", opt.seed},
                           {"runs", opt.repeat ? opt.repeat : 1000},
                           {"corpus", u8(out / "corpus")},
                           {"artifacts", Json::array()}};
            actual_args = {"-runs=" + std::to_string(opt.repeat ? opt.repeat : 1000),
                           "-seed=" + std::to_string(opt.seed), "-artifact_prefix=" + u8(out) + "/",
                           u8(out / "corpus")};
        }
        int count = opt.command == "bench" ? (opt.repeat ? opt.repeat : 5) : 1;
        std::vector<double> timings;
        bool invalid_event = false;
        for (int i = opt.command == "bench" ? -opt.warmup : 0; i < count; ++i) {
            auto start = std::chrono::steady_clock::now();
            auto settings = opt;
            if (node.cfg.contains("native") && !settings.timeout)
                settings.timeout = node.cfg.at("native").value("timeout", 0);
            auto r = run_job(exe, actual_args, node.dir, settings, true);
            double ms =
                std::chrono::duration<double, std::milli>(std::chrono::steady_clock::now() - start)
                    .count();
            if (i < 0 && !r.status)
                continue;
            timings.push_back(ms);
            row["status"] = r.status;
            if (opt.command == "test" || opt.command == "compare") {
                row["stdoutSha256"] = hash(r.out);
                row["stderrSha256"] = hash(r.err);
            }
            std::istringstream lines(r.out);
            string line;
            bool received = false;
            while (std::getline(lines, line)) {
                if (line.starts_with("CX_RESULT ")) {
                    auto data = Json::parse(line.substr(10), nullptr, false);
                    if (!data.is_object() || received) {
                        invalid_event = true;
                        row["status"] = 1;
                        std::cerr << "invalid test event in " << id << "\n";
                        continue;
                    }
                    // File sizes are facts about the selected executable. Never take
                    // this field from a program under test.
                    data.erase("testBinaryBytes");
                    row["observation"] = std::move(data);
                    received = true;
                } else if (!opt.json)
                    std::cout << line << "\n";
            }
            if (!r.err.empty() && (r.status || opt.command != "fuzz" || verbose))
                std::cerr << r.err;
            if (opt.command == "fuzz") {
                row["fuzz"]["exitCode"] = r.status;
                row["fuzz"]["stderr"] = r.err.substr(0, 16384);
                auto out = local(plan.root, ".cx/fuzz/" + hash(id).substr(0, 16), "fuzz outputs");
                if (r.status)
                    for (auto &e : fs::directory_iterator(out)) {
                        if (!e.is_regular_file() || fs::is_symlink(e.path()))
                            continue;
                        auto path = u8(e.path());
                        if (r.err.find(path) == string::npos)
                            continue;
                        row["fuzz"]["artifacts"].push_back(
                            {{"file", path},
                             {"sha256", file_hash(e.path())},
                             {"replay", Strings{u8(exe), path, "-runs=1"}}});
                    }
            }
            if (r.status) {
                row["stderr"] = r.err.substr(0, 16384);
                row["stdout"] = r.out.substr(0, 16384);
                break;
            }
        }
        if (invalid_event)
            row["status"] = 1;
        if (contract.contains("entry")) {
            auto sample = contract.contains("case") ? contract.at("case")
                                                    : contract.value("sample", Json::object());
            auto observed = row.value("observation", Json::object());
            if (sample.contains("want") && (!observed.contains("actual") ||
                                            !value_matches(observed.at("actual"), sample.at("want"),
                                                           sample.value("tolerance", 0.)))) {
                row["status"] = 1;
                row["violation"] = "expected output";
                if (!observed.contains("actual"))
                    row["evidence"] = "insufficient";
            }
        }
        row["elapsedMs"] = timings.front();
        if (opt.command == "bench") {
            row["samplesMs"] = timings;
            std::sort(timings.begin(), timings.end());
            double median = (timings[(timings.size() - 1) / 2] + timings[timings.size() / 2]) / 2;
            row["medianMs"] = median;
            row["warmup"] = opt.warmup;
            row["p95Ms"] = timings.at((95 * timings.size() + 99) / 100 - 1);
            row["minMs"] = timings.front();
            row["maxMs"] = timings.back();
            double mean = std::accumulate(timings.begin(), timings.end(), 0.) / timings.size(),
                   sum = 0.;
            for (auto t : timings)
                sum += (t - mean) * (t - mean);
            row["relativeDeviation"] = mean > 0 ? std::sqrt(sum / timings.size()) / mean : 0.;
            row["timingScope"] = "process start to exit";
            if (!opt.json)
                std::cout << id << "  median " << median << " ms  min " << timings.front() << " ms  max "
                     << timings.back() << " ms\n";
        }
        if (contract.contains("budget")) {
            auto observation = row.value("observation", Json::object());
            auto &budget = contract.at("budget");
            if (budget.contains("testBinaryBytes") && !binary_bytes.is_null()) {
                observation["testBinaryBytes"] = binary_bytes;
                row["observation"] = observation;
            }
            for (auto field :
                 {"peakExtraBytes", "allocationCount", "allocatedBytes", "remainingBytes",
                  "copiedBytes", "blockingCallCount", "testBinaryBytes"}) {
                if (!budget.contains(field) &&
                    !(string(field) == "peakExtraBytes" && budget.contains("peakIncreaseBytes")))
                    continue;
                auto &check = row["resourceChecks"][field];
                check["source"] = string(field) == "testBinaryBytes" ? "executable" : "reported";
                if (budget.contains(field))
                    check["limit"] = budget.at(field);
                if (!observation.contains(field) || !observation.at(field).is_number_unsigned()) {
                    check["status"] = "insufficient";
                    std::cerr << "cx[budget] " << id << " lacks measured " << field << "\n";
                    row["status"] = 1;
                    row["evidence"] = "insufficient";
                    continue;
                }
                const auto &actual = observation.at(field);
                check["actual"] = actual;
                if (!budget.contains(field)) {
                    check["status"] = "measured";
                    continue;
                }
                const auto &limit = budget.at(field);
                const bool exceeded = actual.get<uint64_t>() > limit.get<uint64_t>();
                check["status"] = exceeded ? "exceeded" : "passed";
                std::cerr << "  Budget  " << id << "  " << field << " " << actual.dump() << " / " << limit.dump()
                     << (string(field) == "testBinaryBytes" ? " (test executable)" : " (reported)")
                     << (exceeded ? " exceeded\n" : "\n");
                if (exceeded) {
                    row["status"] = 1;
                    row["violation"] = field;
                }
            }
            if (relative && (opt.command == "test" || opt.command == "compare")) {
                string verdict = "missing-baseline";
                if (observation.contains("peakExtraBytes") &&
                    observation.at("peakExtraBytes").is_number_unsigned()) {
                    const auto current = observation.at("peakExtraBytes").get<uint64_t>();
                    if (baseline.is_object()) {
                        const auto previous = baseline.at("cases").value(id, Json::object());
                        const auto prior = previous.value("observation", Json::object());
                        if (previous.value("status", 1) != 0 ||
                            previous.value("contract", Json(nullptr)) != contract ||
                            previous.value("inputs", Json(nullptr)) != sources ||
                            previous.value("arguments", Json(nullptr)) != Json(args))
                            verdict = "incompatible-baseline";
                        else if (!prior.contains("peakExtraBytes") ||
                                 !prior.at("peakExtraBytes").is_number_unsigned())
                            verdict = "insufficient-evidence";
                        else {
                            const auto before = prior.at("peakExtraBytes").get<uint64_t>();
                            const auto increase = current > before ? current - before : 0;
                            const auto limit = budget.at("peakIncreaseBytes").get<uint64_t>();
                            row["peakBeforeBytes"] = before;
                            row["peakIncreaseBytes"] = increase;
                            verdict = increase <= limit ? "passed" : "exceeded";
                            std::cerr << "  Memory  " << id << "  tracked peak " << before << " -> "
                                 << current << " bytes, increase " << increase << " / " << limit
                                 << "\n";
                        }
                    } else if (opt.command == "test" && (opt.record_baseline || !opt.save.empty()))
                        verdict = "recorded";
                } else
                    verdict = "insufficient-evidence";
                row["peakComparison"] = verdict;
                if (verdict != "passed" && verdict != "recorded") {
                    row["status"] = 1;
                    row["violation"] = "peakIncreaseBytes";
                    if (verdict != "exceeded")
                        row["evidence"] = "insufficient";
                    std::cerr << "cx[budget] " << id << " " << verdict;
                    if (verdict == "missing-baseline")
                        std::cerr << ". Run cx test --save NAME, then cx test --since NAME";
                    std::cerr << "\n";
                }
            }
        }
        if (baseline.is_object() && baseline.at("cases").contains(id)) {
            const auto &previous = baseline.at("cases").at(id);
            if (previous.at("contract") != contract || previous.at("inputs") != sources ||
                previous.at("arguments") != Json(args)) {
                row["status"] = 1;
                row["evidence"] = "incompatible";
                std::cerr << "cx[baseline] " << id << " inputs or criteria changed\n";
            }
        }
        if (row.at("status") == 0) {
            ++passed;
            if (row.value("peakComparison", "") == "recorded")
                std::cerr << "  Sample  " << id << " peak recorded, no relative comparison\n";
            else
                std::cerr << "    PASS  " << id << "\n";
        } else {
            ++failed;
            std::cerr << "    FAIL  " << id << " (exit " << row.at("status").dump() << ")\n";
            if (opt.command == "test") {
                auto exact = opt;
                exact.workspace = exact.affected = false;
                exact.locked = exact.offline = true;
                exact.selector = node.alias;
                exact.label = id;
                exact.filter.clear();
                exact.tag.clear();
                exact.modules.clear();
                exact.save.clear();
                auto argv = forward(exact, "test");
                if (exact.channel_preview)
                    argv.insert(argv.begin(), "+preview");
                argv.insert(argv.begin(), {"--manifest-path", u8(plan.root / "cx.toml")});
                argv.insert(argv.begin(), "cx");
                argv.emplace_back("--json");
                row["replay"] = {{"cwd", u8(plan.root)}, {"argv", argv}};
                std::cerr << "  Replay  cx test -p " << node.alias << " --case " << id << "\n";
            }
        }
        results[id] = row;
        if (opt.command == "test")
            save_snapshot(plan.root, "case/" + id, row);
    };
    test_cases(node, label, opt, one);
}

void Suite::run_cx_test(const Node& node, const string& label, const Path& exe,
                        const string& key, const TestImports& scope) {
    const auto& native = node.cfg.at("native");
    const auto target = cx_test_target(native);
    const auto prefix = node.alias + '/' + label;
    if (!opt.modules.empty()) fail("test-runner", "native cx-test registries do not carry per-unit module import selection");
    string exact;
    if (!opt.label.empty() && opt.label != prefix) {
        const auto begin = prefix + '/';
        if (!opt.label.starts_with(begin)) { selection[prefix] = "excluded by cx-test target identifier"; return; }
        exact = opt.label.substr(begin.size());
    }
    if (!pattern_selected(node, prefix, label, native.value("tags", Strings{}), scope.source)) {
        selection[prefix] = "excluded by manifest target pattern"; return;
    }
    const auto platform_exclusion = cx_test_platform_exclusion(target, plan.target);
    if (!platform_exclusion.empty()) {
        selection[prefix] = platform_exclusion; return;
    }
    const auto arguments = cx_test_arguments(target, opt, exact);
    if (list_tests(opt)) {
        selection[prefix] = "configured cx-test runner target";
        results[prefix] = {{"runner", "cx-test"}, {"kind", "runner-target"}, {"arguments", arguments},
            {"entry", "registered unit tests in the built executable"}, {"tags", Json::array()},
            {"discovery", "target configuration only; no test executable was run"}};
        if (!target.working_directory.empty())
            results[prefix]["workingDirectory"] = target.working_directory;
        if (native.at(native.contains("testRunner") ? "testRunner" : "test-runner").contains("environment"))
            results[prefix]["environmentNames"] = cx_test_environment_names(target);
        return;
    }
    if (exe.empty()) fail("test-runner", "missing executable for selected cx-test target " + prefix);
    auto settings = opt;
    if (!settings.timeout) settings.timeout = native.value("timeout", 0);
    const auto cwd = cx_test_working_directory(target, node.dir, settings);
    const auto environment = cx_test_environment(target, settings);
    const auto execution = [&] {
        if (environment.empty()) return run_job(exe, arguments, cwd, settings, true);
        auto [program, command] = job_command(exe, arguments, cwd, settings);
        return child::run_logged(program, command, cwd, true, environment);
    }();
    auto observed = cx_test_observation(execution.out, execution.status, prefix);
    Json contract{{"runner", "cx-test"}, {"settings", cx_test_public_settings(native, target)}};
    unit_runners[prefix] = {{"runner", "cx-test"}, {"program", u8(exe)}, {"programId", key},
        {"directory", u8(cwd)}, {"arguments", arguments}, {"exitCode", execution.status},
        {"report", observed.report}, {"problem", observed.problem}, {"invocations", observed.invocations},
        {"stderr", execution.err.substr(0, 65536)}, {"stderrTruncated", execution.err.size() > 65536}};
    if (!observed.problem.empty()) {
        unit_runners[prefix]["stdout"] = execution.out.substr(0, 65536);
        unit_runners[prefix]["stdoutTruncated"] = execution.out.size() > 65536;
    }
    for (auto& [id, row] : observed.cases.items()) {
        row["arguments"] = arguments; row["contract"] = contract;
        row["programId"] = key; row["inputs"] = Json::object();
        results[id] = std::move(row);
        selection[id] = opt.affected ? "rerun: registered unit inputs are not scenario contracts" : "selected by cx-test runner";
        imports[id] = {{"source", scope.source}, {"direct", scope.direct}, {"reachable", scope.reachable},
            {"matched", Json::array()}, {"available", false}, {"reason", "native registry reports no per-unit module import graph"}};
        if (!opt.json) std::cerr << "    " << results.at(id).at("outcome").get<string>() << "  " << id << '\n';
    }
    passed += observed.passed; failed += observed.failed; skipped += observed.skipped;
    if (!observed.problem.empty()) {
        ++failed;
        selection[prefix] = "cx-test runner failed to return a complete successful execution";
        results[prefix] = {{"runner", "cx-test"}, {"kind", "runner-error"},
            {"status", execution.status ? execution.status : 1}, {"problem", observed.problem},
            {"arguments", arguments}, {"contract", contract}, {"programId", key}, {"inputs", Json::object()}};
        std::cerr << "cx[test-runner] " << prefix << ": " << observed.problem << '\n';
    }
    if (!execution.err.empty()) std::cerr << execution.err;
}

void Suite::report_coverage(const Path &object, const Path &) {
    auto notes = object;
    notes.replace_extension(".gcno");
    if (!fs::is_regular_file(notes))
        return;
    auto r =
        run_process(!opt.coverage_tool.empty() ? opt.coverage_tool
                    : opt.target_root.empty()  ? tool("gcov")
                                               : opt.target_root / "bin/aarch64-linux-gnu-gcov-16",
                    {"--json-format", "--stdout", u8(notes)}, object.parent_path());
    if (r.status)
        fail("coverage", r.err);
    auto data = Json::parse(r.out);
    for (auto &file : data.at("files")) {
        auto p = path(file.at("file"));
        if (p.is_relative())
            p = path(data.at("current_working_directory")) / p;
        // Inline functions and templates frequently live in the importing test's
        // gcno. Count the original file named by each record across all objects.
        p = fs::weakly_canonical(p);
        if (!inside(plan.root, p) || file.at("lines").empty())
            continue;
        auto rel = p.lexically_relative(plan.root);
        bool hidden = false;
        for (auto &part : rel)
            if (part == "tests" || part == "test" || part == "third_party" || part == ".cx")
                hidden = true;
        if (hidden)
            continue;
        auto key = u8(rel);
        if (!coverage.contains(key))
            coverage[key] = Json::object();
        auto &lines = coverage[key];
        for (auto &line : file.at("lines")) {
            auto n = line.at("line_number").dump();
            auto count = line.at("count").get<int64_t>();
            lines[n] = lines.value(n, int64_t(0)) + count;
        }
    }
}
namespace {
void summarize_benchmarks(const Plan &plan, const Options &opt, Json &report) {
    auto state = load_snapshot(plan.root, "build");
    string cpu = "unknown";
    std::ifstream cpuinfo("/proc/cpuinfo");
    string line;
    while (std::getline(cpuinfo, line))
        if (line.starts_with("model name")) {
            cpu = trim(line.substr(line.find(':') + 1));
            break;
        }
    Json context = {{"cpu", cpu},
                    {"host", host().id},
                    {"target", plan.target.id},
                    {"compiler", state.at("compiler")},
                    {"release", opt.release},
                    {"asan", opt.asan},
                    {"ubsan", opt.ubsan},
                    {"tsan", opt.tsan},
                    {"sandbox", opt.isolated},
                    {"timeout", opt.timeout},
                    {"warmup", opt.warmup},
                    {"scope", "wall time including launch and shutdown"}};
    report["environment"] = context;
    if (opt.baseline.empty())
        return;
    auto prior = load_snapshot(plan.root, "bench/" + opt.baseline);
    if (!prior.is_object())
        fail("bench", "no benchmark baseline named " + opt.baseline);
    if (prior.at("environment") != context)
        fail("bench", "CPU, compiler, target or timing configuration changed");
    Json deltas = Json::object();
    for (auto &[key, old] : prior.at("cases").items()) {
        auto &diff = deltas[key];
        if (!report.at("cases").contains(key)) {
            diff["status"] = "not-run";
            continue;
        }
        auto &sample = report.at("cases").at(key);
        if (old.at("contract") != sample.at("contract") ||
            old.at("arguments") != sample.at("arguments") ||
            old.at("inputs") != sample.at("inputs") || sample.at("status") != 0) {
            diff["status"] = "not-comparable";
            continue;
        }
        double a = old.at("medianMs"), b = sample.at("medianMs");
        diff["beforeMedianMs"] = a;
        diff["afterMedianMs"] = b;
        diff["p95DeltaMs"] = sample.at("p95Ms").get<double>() - old.at("p95Ms").get<double>();
        if (a > 0.)
            diff["medianChangePercent"] = 100. * (b - a) / a;
        bool noisy = sample.at("relativeDeviation") > 0.10 || old.at("relativeDeviation") > 0.10;
        bool sparse = old.at("samplesMs").size() < 5 || sample.at("samplesMs").size() < 5;
        diff["status"] = sparse  ? "insufficient-samples"
                         : noisy ? "inconclusive-noise"
                                 : "observed";
    }
    report["comparison"] = deltas;
    if (!opt.json)
        std::cout << deltas.dump(2) << "\n";
}
} // namespace
int Suite::finish(const string &source_input_id, const Json* build) {
    if (list_tests(opt)) {
        if (opt.json)
            std::cout << json_text({{"format", "cx-test-list/1"},
                               {"schema", 1},
                               {"target", plan.target.id},
                               {"available", selection.size()},
                               {"selected", results.size()},
                               {"cases", results},
                               {"selection", selection},
                               {"imports", imports},
                               {"moduleFilter", opt.modules}});
        else {
            for (const auto &[id, reason] : selection.items())
                std::cout << (results.contains(id) ? "* " : "  ") << id << "  " << reason.get<string>()
                     << '\n';
            std::cout << results.size() << " of " << selection.size() << " cases selected\n";
        }
        return 0;
    }
    if (!passed && !failed && !skipped && opt.command == "test" &&
        (!opt.modules.empty() || !opt.label.empty())) {
        internal::Failure error("test-selection", "no matching test cases; see cx test --list");
        error.evidence = {
            {"cases", selection}, {"imports", imports}, {"moduleFilter", opt.modules}};
        throw error;
    }
    if (!passed && !failed && !skipped)
        fail("test", "no matching entries under " + case_directory(opt) + "/");
    Json report = {{"schema", 1},
                   {"host", host().id},
                   {"target", plan.target.id},
                   {"execution", target_runner(opt.target)},
                   {"command", opt.command},
                   {"cases", results},
                   {"selection", selection}};
    if (opt.command == "test") {
        report["imports"] = imports;
        report["moduleFilter"] = opt.modules;
        if (!unit_runners.empty()) {
            report["unitRunners"] = unit_runners;
            report["registeredInvocations"] = cx_test_invocations_summary(unit_runners);
        }
    }
    if (opt.command == "bench")
        summarize_benchmarks(plan, opt, report);
    if (measurement.is_object())
        report["measurement"] = measurement;
    if (baseline.is_object()) {
        report["baseline"] = opt.baseline;
        report["baselineId"] = hash(baseline.dump());
        Json changes = Json::object();
        for (const auto &[id, old] : baseline.at("cases").items()) {
            if (opt.command == "test" && !opt.label.empty() && id != opt.label)
                continue;
            if (opt.command == "test" && !opt.modules.empty()) {
                if (!baseline.at("imports").contains(id))
                    fail("baseline", "missing baseline imports for " + id);
                auto scope = baseline.at("imports").at(id).at("reachable").get<std::set<string>>();
                if (matching_modules(opt, scope).empty())
                    continue;
            }
            if (!opt.filter.empty() && !id.contains(opt.filter))
                continue;
            if (!opt.tag.empty()) {
                auto tags = old.at("contract").value("tags", Strings{});
                if (std::find(tags.begin(), tags.end(), opt.tag) == tags.end())
                    continue;
            }
            if (!results.contains(id)) {
                changes[id] = "removed or not replayed";
                ++failed;
                continue;
            }
            const auto &value = results.at(id);
            if (value.at("contract") != old.at("contract") ||
                value.at("inputs") != old.at("inputs") ||
                value.at("arguments") != old.at("arguments"))
                changes[id] = "input or acceptance criteria changed";
            else if (value.at("status") != old.at("status"))
                changes[id] = "exit status changed";
            else if (value.value("observation", Json(nullptr)) !=
                     old.value("observation", Json(nullptr)))
                changes[id] = "observations changed";
        }
        for (const auto &[id, _] : results.items())
            if (!baseline.at("cases").contains(id))
                changes[id] = "added";
        report["changes"] = changes;
        if (!opt.json)
            std::cout << changes.dump(2) << "\n";
    }
    if (opt.command == "coverage") {
        if (coverage.empty())
            fail("coverage", "no instrumented library source lines");
        report["lineCounts"] = coverage;
        for (const auto &[name, lines] : coverage.items()) {
            int covered = 0;
            for (const auto &v : lines)
                if (v.get<int64_t>() > 0)
                    ++covered;
            if (!opt.json)
                std::cout << name << "  " << covered << "/" << lines.size() << " lines\n";
        }
        write(plan.root / ".cx/coverage.json", report.dump(2) + "\n");
    }
    if(build)report["build"]=*build;
    if(build && opt.impact_facts && opt.command=="test" && build->contains("impact")) {
        auto& impact=report["build"]["impact"];
        Json actual=Json::array();
        for(const auto& [id,reason]:selection.items()) {
            const bool observed=results.contains(id);
            Json item={{"case",id},{"selection",reason},{"observed",observed}};
            if(observed) {
                const auto& row=results.at(id);
                item["outcome"]=row.value("outcome",row.value("status",1)==0?"passed":"failed");
                if(row.contains("status"))item["status"]=row.at("status");
                if(row.contains("programId"))item["programId"]=row.at("programId");
            }
            actual.push_back(std::move(item));
        }
        impact["testPlan"]=std::move(actual);
        // Native processes can observe undeclared inputs. An unchanged image
        // is evidence for the linker only, never for skipping a native test.
        impact["testReuse"]="unbounded-native-inputs";
    }
    report["passed"] = passed;
    report["failed"] = failed;
    report["skipped"] = skipped;
    if (opt.command == "test")
        derived_evidence(plan.root, "latest/test", report, source_input_id);
    else
        save_snapshot(plan.root, "latest/" + opt.command, report);
    if (!opt.save.empty() && (opt.command == "test" || opt.command == "bench")) {
        if (failed)
            fail("baseline", "cannot save a failing baseline");
        save_snapshot(plan.root, (opt.command == "bench" ? "bench/" : "tests/") + opt.save, report);
    }
    if (opt.json && opt.command != "doc")
        std::cout << json_text(report);
    std::cerr << "   Tests  " << passed << " passed, " << failed << " failed, " << skipped
         << " skipped\n";
    return failed ? 1 : 0;
}
} // namespace cx
