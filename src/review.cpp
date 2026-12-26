#include "cx.hpp"
#include <iostream>
#include "snapshot.hpp"
#include "review_scenarios.hpp"
#include "review_dependencies.hpp"
#include "parallel.hpp"
#include "cross.hpp"
#include <algorithm>
#include <regex>
#include <functional>
#include <limits>
#include <sstream>

namespace cx {
namespace {
Json run_snapshot(const Path &dir, const Options &opts, bool fixed_dependencies) {
    auto args = forward(opts, "test");
    args.emplace_back("--observe");
    args.emplace_back("--json");
    auto r = run_process(this_exe(), args, dir);
    auto data = Json::parse(r.out, nullptr, false);
    if (!data.is_object() || !data.contains("cases")) {
        Json result = {{"status", "not-run"},
                       {"reason", "The selected tests did not produce execution evidence"},
                       {"exitCode", r.status},
                       {"host", host().id},
                       {"target", opts.target.empty() ? host().id : opts.target},
                       {"execution", target_runner(opts.target)}};
        // Compiler messages can contain source text, private paths or arbitrary
        // subprocess output. Retain only the bounded CX diagnostic category.
        if (data.is_object() && data.contains("format") && data.at("format") == "cx-error/1" &&
            data.contains("error") && data.at("error").is_object() &&
            data.at("error").contains("code") && data.at("error").at("code").is_string()) {
            const auto &code = data.at("error").at("code").get_ref<const string &>();
            if (code.size() <= 64 && std::regex_match(code, std::regex("[a-z][a-z0-9-]*"))) {
                result["errorCode"] = code;
                result["reason"] = "The selected tests could not run (cx[" + code + "])";
            }
        }
        return result;
    }
    Json result = {{"status", r.status ? "failed" : "passed"},
                   {"exitCode", r.status},
                   {"cases", data.at("cases")},
                   {"passed", data.at("passed")},
                   {"failed", data.at("failed")},
                   {"host", host().id},
                   {"target", opts.target.empty() ? host().id : opts.target},
                   {"execution", target_runner(opts.target)}};
    auto build = load_snapshot(dir, "build");
    if (build.is_object()) {
        result["compiler"] = build.at("compiler");
        result["target"] = build.at("plan").at("target");
        if (fixed_dependencies)
            result["registryInputs"] = review_inputs(dir, build, data);
    }
    if (opts.semantic) {
        Options clang = opts;
        clang.compiler = "clang";
        clang.locked = fixed_dependencies;
        auto query = forward(clang, "inspect");
        query.push_back("--json");
        auto response = run_process(this_exe(), query, dir);
        if (response.status) {
            result["semantic"] = "unavailable";
            result["semanticReason"] = response.err.substr(0, 2048);
        } else {
            auto facts = Json::parse(response.out);
            Json calls = Json::object();
            for (auto &call : facts.at("calls")) {
                auto id = Json::array({call.at("label"), call.at("caller"), call.at("expression"),
                                       call.value("context", ""), call.value("callerUsr", "")})
                              .dump();
                calls[id].push_back({{"usr", call.at("usr")},
                                     {"signature", call.at("signature")},
                                     {"direct", call.at("direct")}});
            }
            result["semantic"] = "clang";
            result["calls"] = std::move(calls);
        }
    }
    return result;
}
Json compare_cases(const Json &before, const Json &now, bool &eligible) {
    Json changes = Json::object();
    if (!before.contains("cases") || !now.contains("cases")) {
        eligible = false;
        return changes;
    }
    if (before.at("cases").size() != now.at("cases").size())
        eligible = false;
    for (auto &[id, old] : before.at("cases").items()) {
        auto &change = changes[id];
        if (!now.at("cases").contains(id)) {
            change["status"] = "missing";
            eligible = false;
            continue;
        }
        const auto &item = now.at("cases").at(id);
        if (old.at("contract") != item.at("contract") || old.at("inputs") != item.at("inputs") ||
            old.at("arguments") != item.at("arguments")) {
            change["status"] = "criterion-changed";
            eligible = false;
            continue;
        }
        change["status"] = item.at("status") == 0 ? "passed" : "failed";
        change["baselineStatus"] = old.at("status") == 0 ? "passed" : "failed";
        change["before"] = old.value("observation", Json(nullptr));
        change["after"] = item.value("observation", Json(nullptr));
        change["outputChanged"] = change.at("before") != change.at("after");
        if (item.contains("resourceChecks")) {
            change["resourceChecks"] = item.at("resourceChecks");
            for (const auto &check : item.at("resourceChecks")) {
                if (check.at("status") == "insufficient") {
                    change["status"] = "insufficient";
                    eligible = false;
                } else if (check.at("status") == "exceeded" && change["status"] != "insufficient") {
                    change["status"] = "budget-exceeded";
                    eligible = false;
                }
            }
        }
        if (change["before"].contains("peakExtraBytes") &&
            change["after"].contains("peakExtraBytes") &&
            change["before"].at("peakExtraBytes").is_number_unsigned() &&
            change["after"].at("peakExtraBytes").is_number_unsigned()) {
            const auto before_bytes = change["before"].at("peakExtraBytes").get<uint64_t>();
            const auto after_bytes = change["after"].at("peakExtraBytes").get<uint64_t>();
            if (after_bytes >= before_bytes)
                change["peakDeltaBytes"] = after_bytes - before_bytes;
            else if (before_bytes - after_bytes <= uint64_t((std::numeric_limits<int64_t>::max)()))
                change["peakDeltaBytes"] = -static_cast<int64_t>(before_bytes - after_bytes);
            else
                change["peakDecreaseBytes"] = before_bytes - after_bytes;
        }
        if (old.at("contract").contains("budget") &&
            old.at("contract").at("budget").contains("peakIncreaseBytes")) {
            auto cap = old.at("contract").at("budget").at("peakIncreaseBytes");
            change["maximumPeakIncreaseBytes"] = cap;
            if (!change.contains("peakDeltaBytes") && !change.contains("peakDecreaseBytes")) {
                change["status"] = "insufficient";
                eligible = false;
            } else if (change.contains("peakDeltaBytes") &&
                       change.at("peakDeltaBytes").is_number_unsigned() &&
                       change.at("peakDeltaBytes").get<uint64_t>() > cap.get<uint64_t>() &&
                       change["status"] != "insufficient") {
                change["status"] = "budget-exceeded";
                eligible = false;
            }
        }
        if (item.at("status") != 0)
            eligible = false;
    }
    return changes;
}
string html_escape(const string &text) {
    string out;
    for (char ch : text) {
        if (ch == '<')
            out += "&lt;";
        else if (ch == '>')
            out += "&gt;";
        else if (ch == '&')
            out += "&amp;";
        else
            out += ch;
    }
    return out;
}
string observation(const Json &value) {
    if (!value.is_object())
        return "—";
    auto actual = value.value("actual", Json(nullptr));
    string chip;
    if (actual.is_array() && actual.size() == 4 &&
        std::all_of(actual.begin(), actual.end(),
                    [](auto &v) { return v.is_number_unsigned() && v <= 255; })) {
        chip = "<i style=\"background:rgba(" + actual[0].dump() + "," + actual[1].dump() + "," +
               actual[2].dump() + "," + std::to_string(actual[3].get<double>() / 255.) + ")\"></i>";
    }
    return chip + "<code>" + html_escape(actual.dump()) + "</code>" +
           (value.contains("peakExtraBytes")
                ? "<small>" + html_escape(value.at("peakExtraBytes").dump()) + " B tracked</small>"
                : "");
}
void review_page(const Json &report, const string &dest) {
    auto file = fs::absolute(path(dest));
    if (fs::exists(file) || fs::is_symlink(file))
        fail("change", "--out needs a new file");
    std::ostringstream out;
    out << R"HTML(<!doctype html><html lang="en"><meta charset="utf-8"><meta name="viewport" content="width=device-width, initial-scale=1">
<title>CX · Change review</title><style>body{font:16px/1.55 system-ui;color:#162e36;max-width:1080px;padding:4vw;margin:auto;background:#f5f8f7}
h1{letter-spacing:-2px;font-size:42px}b{color:#006a5e}section{margin-top:26px;background:white;padding:24px;border:1px solid #dce7e6;border-radius:12px;overflow:auto}
table{width:100%;border-collapse:collapse}td,th{text-align:left;vertical-align:middle;padding:12px;border-bottom:1px solid #dce7e6}small{display:block;color:#61757a}
i{display:inline-block;width:32px;height:26px;vertical-align:middle;margin-right:10px;border:1px solid #556f7977;border-radius:5px}pre{white-space:pre-wrap}</style>
<b>CX / CHANGE REVIEW</b><h1>)HTML"
        << html_escape(report.at("baseline").get<string>()) << "</h1><p>"
        << html_escape(report.at("host").get<string>())
        << " · Selected cases only · Latency is not compared in parallel runs.</p>";
    for (auto &candidate : report.at("candidates")) {
        out << "<section><h2>" << html_escape(candidate.at("name")) << "</h2><b>"
            << html_escape(candidate.at("status")) << "</b><p>Changed source files · "
            << candidate.at("changed").size() << " · Protected edits · "
            << candidate.at("protected").size() << "</p>";
        if (candidate.contains("dependency")) {
            const auto &dep = candidate.at("dependency");
            auto source = [](const Json &entry) {
                return html_escape(entry.at("package").get<string>() + "@" +
                                   entry.at("version").get<string>());
            };
            out << "<p>" << source(dep.at("before")) << " → " << source(dep.at("after")) << " · "
                << dep.at("changes").size() << " package changes · "
                << dep.at("coverage").at("shared").size() << " shared import or include paths"
                << "<small>Proposed source SHA-256 · "
                << html_escape(dep.at("after").at("sourceSha256")) << "</small></p>";
        }
        out << "<table><thead><tr><th>Scenario</th><th>Baseline</th><th>Candidate</th><th>Result</"
               "th></tr></thead><tbody>";
        for (auto &[id, c] : candidate.at("cases").items())
            out << "<tr><td>" << html_escape(id) << "</td><td>"
                << observation(c.value("before", Json(nullptr))) << "</td><td>"
                << observation(c.value("after", Json(nullptr))) << "</td><td>"
                << html_escape(c.at("status")) << "</td></tr>";
        for (auto &[id, call] : candidate.at("scenarios").items())
            out << "<tr><td>Call · " << html_escape(id) << "<small>Expected "
                << html_escape(call.at("expected").dump()) << "</small></td><td>"
                << observation(call.at("before")) << "</td><td>" << observation(call.at("after"))
                << "</td><td>" << html_escape(call.at("status")) << "<small>Binding · "
                << html_escape(call.at("bindingVerdict")) << "</small></td></tr>";
        out << "</tbody></table><pre>" << html_escape(candidate.value("reason", ""))
            << "</pre></section>";
    }
    out << "</html>";
    write(file, out.str());
}

struct Candidate {
    string name;
    Tree files;
    Strings changed, protected_edits;
    DependencyTrial alternative;
    Json result;
};
Json freeze(const Options &o) {
    return {{"package", o.selector}, {"features", o.features},     {"workspace", o.workspace},
            {"filter", o.filter},    {"compiler", o.compiler},     {"cpp", o.cpp},
            {"target", o.target},    {"experiment", o.experiment}, {"runtime", o.runtime},
            {"cuda", o.cuda},        {"cudaArch", o.cuda_arch},    {"cublas", o.cublas},
            {"cudnn", o.cudnn},      {"release", o.release},       {"strict", o.strict},
            {"asan", o.asan},        {"ubsan", o.ubsan},           {"tsan", o.tsan},
            {"timeout", o.timeout},  {"sandbox", o.isolated},      {"locked", o.locked},
            {"wasmExports", o.wasm_exports}, {"wasmExceptions", o.wasm_exceptions},
            {"wasmSimd", o.wasm_simd}, {"wasmReactor", o.wasm_reactor}};
}
Options restore(const Options &original, const Json &cfg) {
    Options o = original;
    auto text_setting = [&](const string &key, string &value) {
        if (!value.empty() && cfg.at(key) != value)
            fail("change", "frozen " + key + " differs from request");
        value = cfg.at(key);
    };
    text_setting("package", o.selector);
    text_setting("filter", o.filter);
    text_setting("compiler", o.compiler);
    text_setting("target", o.target);
    text_setting("experiment", o.experiment);
    if (cfg.contains("runtime"))
        text_setting("runtime", o.runtime);
    auto architectures = cfg.value("cudaArch", Strings{});
    if ((!o.cuda_arch.empty() && o.cuda_arch != architectures) ||
        (o.cuda && !cfg.value("cuda", false)) || (o.cublas && !cfg.value("cublas", false)) ||
        (o.cudnn && !cfg.value("cudnn", false)))
        fail("change", "CUDA options differ from frozen inputs");
    o.cuda_arch = std::move(architectures);
    o.cuda = cfg.value("cuda", false);
    o.cublas = cfg.value("cublas", false);
    o.cudnn = cfg.value("cudnn", false);
    auto exports = cfg.value("wasmExports", Strings{});
    if ((!o.wasm_exports.empty() && o.wasm_exports != exports) ||
        (o.wasm_exceptions && !cfg.value("wasmExceptions", false)) ||
        (o.wasm_simd && !cfg.value("wasmSimd", false)) ||
        (o.wasm_reactor && !cfg.value("wasmReactor", false)))
        fail("change", "WebAssembly options differ from frozen inputs");
    o.wasm_exports = std::move(exports);
    o.wasm_exceptions = cfg.value("wasmExceptions", false);
    o.wasm_simd = cfg.value("wasmSimd", false);
    o.wasm_reactor = cfg.value("wasmReactor", false);
    if (o.cpp && cfg.at("cpp") != o.cpp)
        fail("change", "C++ mode differs from frozen inputs");
    o.cpp = cfg.at("cpp");
    auto features = cfg.value("features", Strings{});
    if (!o.features.empty() && o.features != features)
        fail("change", "feature selection differs from frozen inputs");
    o.features = features;
    if (o.workspace && !cfg.at("workspace").get<bool>())
        fail("change", "workspace selection differs from frozen inputs");
    o.workspace = cfg.at("workspace");
    o.release = cfg.at("release");
    o.strict = o.strict || cfg.at("strict").get<bool>();
    o.asan = o.asan || cfg.at("asan").get<bool>();
    o.ubsan = o.ubsan || cfg.at("ubsan").get<bool>();
    o.tsan = o.tsan || cfg.at("tsan").get<bool>();
    o.isolated = o.isolated || cfg.at("sandbox").get<bool>();
    o.locked = o.locked || cfg.at("locked").get<bool>();
    if (o.tsan && o.asan)
        fail("change", "incompatible sanitizers");
    if (!o.timeout)
        o.timeout = cfg.at("timeout");
    o.offline = true;
    return o;
}
void apply_changes(const Path &root, const Tree &base, const Candidate &chosen,
                   const std::function<void()> &verify) {
    const auto &files = chosen.files;
    auto matches = [](const Tree &expected, const string &key, const Path &dest) {
        return !fs::is_symlink(dest) && (expected.contains(key) ? (fs::is_regular_file(dest) &&
                                                                   read(dest) == expected.at(key))
                                                                : !fs::exists(dest));
    };
    auto put = [](const Tree &tree, const string &key, const Path &dest) {
        if (tree.contains(key))
            write(dest, tree.at(key));
        else if (!fs::remove(dest))
            fail("change", "file disappeared: " + key);
    };
    auto lock = std::make_unique<Lock>(root / ".cx/build.lock");
    if (snapshot(root) != base)
        fail("change", "workspace changed relative to frozen source. Create a new baseline");
    std::vector<std::pair<string, Path>> touched;
    ReviewInstall install;
    try {
        if (chosen.alternative.active())
            install.prepare(root, chosen.alternative);
        for (auto &key : chosen.changed) {
            auto dest = local(root, key, "edit path");
            if (dest != root / path(key) || !matches(base, key, dest))
                fail("change", "edit conflict at " + key);
            put(files, key, dest);
            touched.emplace_back(key, dest);
        }
        lock.reset();
        verify();
        if (snapshot(root) != files)
            fail("change", "workspace changed during verification of the applied result");
        install.commit();
    } catch (...) {
        for (auto it = touched.rbegin(); it != touched.rend(); ++it) {
            auto &[key, dest] = *it;
            if (matches(files, key, dest))
                put(base, key, dest);
            else
                std::cerr << "cx[change] concurrent edit preserved at " << key << "\n";
        }
        throw;
    }
}
} // namespace

string review_revision(const Path &root) { return hash(digests(snapshot(root)).dump()); }
int review_command(const Options &o) { return review_command(o, {}); }
int review_command(const Options &o, const DependencySelection &selection) {
    if (selection.all && o.action != "compare")
        fail("arguments", "--all-dependencies is only for comparing frozen alternatives");
    if (!o.index_dir.empty() && (o.action != "save" || !selection.selected()))
        fail("arguments", "--index-dir is only for resolving alternatives at save time");
    if (selection.selected()) {
        if (o.action == "show" || !o.candidates.empty() || !o.overlay.empty() || o.allow_tools)
            fail("arguments",
                 "select dependency alternatives separately from edits and build tools");
        if (o.action == "apply" && (o.expected.empty() || selection.requests.size() != 1))
            fail("arguments", "apply one frozen --dependency with the trusted --require-id");
    }
    if (!std::regex_match(o.baseline, std::regex("[a-zA-Z0-9][a-zA-Z0-9._-]{0,63}")))
        fail("change", "invalid baseline name");
    if (o.action != "save" && (!o.replays.empty() || o.no_run))
        fail("arguments", "choose --scenario and --scenarios-only when saving a baseline");
    if (o.no_run && (o.replays.empty() || !o.filter.empty()))
        fail("arguments", "--scenarios-only requires --scenario and excludes --filter");
    Project project(fs::current_path());
    auto root = project.root;
    auto dir = local(root, ".cx/changes/" + o.baseline, "frozen change");
    auto manifest = dir / "baseline.json";
    if (fs::is_symlink(root / ".cx") || dir != root / ".cx/changes" / o.baseline)
        fail("path", "symlinked change directory");
    fs::create_directories(dir.parent_path());
    Lock review_lock(dir.parent_path() / "review.lock");
    if (o.action == "save" && !o.expected.empty())
        fail("change", "--require-id is only available when reading a baseline");
    if (o.action == "save") {
        if (fs::exists(dir))
            fail("change", "name already exists. Use a fresh baseline name");
        auto opts = o;
        if (selection.selected())
            opts.isolated = true;
        if (opts.selector.empty() && !opts.workspace)
            opts.selector = project.current;
        auto resolved = plans(project, opts);
        auto &plan = resolved.at(0);
        if (!plan.issues.empty())
            fail("change", join(plan.issues, ", "));
        auto cc = compiler_for(plan, opts);
        auto source = snapshot(root);
        Json record = {{"schema", 1},
                       {"format", "cx-change-baseline/1"},
                       {"testsRequired", !o.no_run},
                       {"name", o.baseline},
                       {"source", digests(source)},
                       {"options", freeze(opts)},
                       {"compiler", cc.data()},
                       {"host", host().id},
                       {"plan", plan.data()}};
        if (cc.generator)
            record["hostCompiler"] = cc.generator->data();
        auto tmp = dir.parent_path() / ("new-" + nonce());
        if (!fs::create_directory(tmp))
            fail("change", "cannot create snapshot");
        try {
            stage(source, tmp / "source");
            auto frozen = plan;
            frozen.root = tmp / "resolved";
            fs::create_directories(frozen.root);
            if (source.contains("cx.lock"))
                write(frozen.root / "cx.lock", source.at("cx.lock"));
            for (auto &[alias, n] : frozen.nodes)
                if (n.registry.is_null())
                    n.dir = (frozen.root / n.dir.lexically_relative(root)).lexically_normal();
            cache_sources(frozen);
            update_lock(frozen, cc, opts);
            record["testLock"] = read(frozen.root / "cx.lock");
            freeze_scenarios(plan, opts, tmp, source, record);
            freeze_dependencies(plan, cc, opts, tmp, source, selection, record);
            record["id"] = hash(record.dump());
            if (snapshot(root) != source)
                fail("change", "workspace changed while freezing source");
            write(tmp / "baseline.json", record.dump(2) + "\n");
            fs::rename(tmp, dir);
        } catch (...) {
            std::error_code ignored;
            fs::remove_all(tmp, ignored);
            throw;
        }
        if (o.json)
            std::cout << record.dump(2) << "\n";
        else
            std::cout << "Frozen " << o.baseline << " · " << source.size() << " inputs · "
                 << record.at("id").get<string>() << "\n";
        return 0;
    }
    if (!fs::is_regular_file(manifest))
        fail("change", "unknown baseline " + o.baseline);
    auto record = Json::parse(read(manifest));
    auto id = record.at("id").get<string>();
    record.erase("id");
    if (hash(record.dump()) != id || record.at("name") != o.baseline)
        fail("change", "baseline metadata changed");
    if (!o.expected.empty() && o.expected != id)
        fail("integrity", "frozen baseline differs from --require-id");
    record["id"] = id;
    auto base = snapshot(dir / "source");
    if (digests(base) != record.at("source"))
        fail("change", "frozen source changed");
    auto dependencies = dependency_trials(dir, record, base, selection);
    const FrozenScenarios calls(dir, record, base);
    const bool tests = record.value("testsRequired", true);
    if (o.action == "show") {
        std::cout << record.dump(2) << "\n";
        return 0;
    }
    auto opts = restore(o, record.at("options"));
    if (selection.selected() && (!opts.isolated || (opts.semantic && opts.compiler != "clang")))
        fail("change", "dependency trials require sandboxed baselines. Save with --compiler clang "
                       "for --semantic");
    if (!tests && !opts.filter.empty())
        fail("arguments", "--filter cannot select tests for a calls-only baseline");
    auto verified = dir / "resolved/.cx/store";
    auto stage_dependencies = [&](const Path &workspace) { stage_packages(verified, workspace); };
    // Derive the same SDK/runtime identity that was frozen. Do not trust the
    // candidate's manifests to select its compiler or its host tools.
    {
        Temp scratch;
        stage(base, scratch.dir);
        write(scratch.dir / "cx.lock", record.at("testLock"));
        stage_dependencies(scratch.dir);
        Project trusted(scratch.dir);
        auto selection = opts;
        selection.locked = true;
        // Preserve the request spelling. "auto" and an explicitly named
        // compiler have different lock keys even when both resolve to CXC.
        // The resulting compiler identity is checked below.
        auto resolved = plans(trusted, selection);
        auto &plan = resolved.at(0);
        if (!plan.issues.empty())
            fail("change", join(plan.issues, ", "));
        auto cc = compiler_for(plan, selection);
        if (record.contains("hostCompiler") != bool(cc.generator) ||
            (cc.generator && cc.generator->data() != record.at("hostCompiler")))
            fail("change", "host compiler differs from baseline");
        if (record.at("host") != host().id || record.at("compiler") != cc.data())
            fail("change", "toolchain or host differs from baseline");
    }
    std::vector<Candidate> pool;
    auto add = [&](const string &name, Tree incoming) {
        auto &c = pool.emplace_back();
        c.name = name;
        c.files = base;
        for (auto &key : modified(base, incoming)) {
            if (!implementation(key)) {
                c.protected_edits.push_back(key);
                continue;
            }
            c.changed.push_back(key);
            if (incoming.contains(key))
                c.files[key] = std::move(incoming.at(key));
            else
                c.files.erase(key);
        }
    };
    for (auto &trial : dependencies) {
        auto &item = pool.emplace_back();
        item.name = trial.request;
        item.files = base;
        item.files[trial.manifest] = trial.contents;
        item.files["cx.lock"] = trial.lock;
        item.changed = modified(base, item.files);
        item.alternative = std::move(trial);
    }
    if (o.candidates.size() > 16)
        fail("change", "compare up to 16 source trees in one run");
    for (auto &name : o.candidates)
        add(name, snapshot(fs::canonical(path(name))));
    if (!o.overlay.empty()) {
        auto patches = Json::parse(read(path(o.overlay)));
        add(o.overlay, apply_overlay(root, base, patches, false));
    }
    if (o.action == "apply" && pool.size() != 1)
        fail("change", "choose exactly one --candidate or --overlay to apply");
    if (pool.empty())
        add("workspace", snapshot(root));
    opts.locked = true;
    auto cores = job_budget(64, o.jobs);
    auto width = std::min({cores, size_t(3), pool.size() + 1});
    opts.jobs = std::max<int>(1, static_cast<int>(cores / width));
    const auto &original_lock = record.at("testLock").get_ref<const string &>();
    auto evaluate = [&](const Path &workspace, const Tree &source, const Options &settings,
                        const DependencyTrial &trial) {
        if (trial.active())
            check_dependency_trial(workspace, settings, record, trial);
        Json result =
            tests ? run_snapshot(workspace, settings, selection.selected())
                  : Json{{"status", "not-selected"}, {"exitCode", 0}, {"cases", Json::object()}};
        result["scenarios"] =
            calls.run(source, record, trial.active() ? trial.store : verified, settings,
                      trial.active() ? trial.lock : original_lock, selection.selected());
        return result;
    };
    Json prior;
    const DependencyTrial original;
    parallel_for(pool.size() + 1, static_cast<int>(width), [&](size_t index) {
        Temp scratch;
        auto &inputs = index ? pool[index - 1].files : base;
        auto &output = index ? pool[index - 1].result : prior;
        stage(inputs, scratch.dir);
        if (snapshot(scratch.dir) != inputs)
            fail("change", "cannot reproduce proposed inputs");
        const auto &alternative = index ? pool[index - 1].alternative : original;
        write(scratch.dir / "cx.lock", alternative.active() ? alternative.lock : original_lock);
        stage_packages(alternative.active() ? alternative.store : verified, scratch.dir);
        if (tests)
            calls.stage_samples(scratch.dir);
        output = evaluate(scratch.dir, inputs, opts, alternative);
    });
    Json report = {
        {"schema", 1},
        {"format", "cx-change-review/1"},
        {"testsRequired", tests},
        {"execution",
         {{"parallelism", width}, {"jobsPerTrial", opts.jobs}, {"latencyComparable", false}}},
        {"baseline", o.baseline},
        {"baselineId", id},
        {"reference", prior},
        {"host", host().id},
        {"conditions", freeze(opts)},
        {"candidates", Json::array()},
        {"applied", false}};
    bool all = true;
    for (auto &c : pool) {
        auto &result = c.result;
        bool eligible = !tests || (result.at("status") == "passed" && prior.contains("cases") &&
                                   !prior.at("cases").empty());
        auto cases = compare_cases(prior, result, eligible);
        auto scenarios = calls.compare(prior, result, eligible);
        Strings reasons;
        bool insufficient = false;
        int exit_code = result.at("exitCode");
        for (const auto &[name, row] : cases.items()) {
            if (row.at("status") == "insufficient" || row.at("status") == "budget-exceeded") {
                insufficient |= row.at("status") == "insufficient";
                reasons.push_back("Resource budget " + name + " · " +
                                  row.at("status").get<string>());
                if (!exit_code)
                    exit_code = 1;
            }
        }
        if (tests && prior.contains("cases") && prior.at("cases").empty())
            reasons.push_back("The baseline has no selected tests");
        for (auto &[name, call] : scenarios.items()) {
            if (call.at("status") != "passed") {
                insufficient |= call.at("status") == "insufficient";
                reasons.push_back("Frozen call " + name + " · " + call.at("status").get<string>());
                if (!exit_code)
                    exit_code = 1;
            }
            if (opts.semantic && call.at("bindingVerdict") == "unverified") {
                reasons.push_back("Missing requested binding evidence for " + name);
                eligible = false;
            }
        }
        if (!c.protected_edits.empty()) {
            eligible = false;
            reasons.push_back("Excluded changes to frozen inputs: " +
                              join(c.protected_edits, ", "));
        }
        if (!prior.contains("cases"))
            reasons.push_back("Baseline could not run: " + prior.value("reason", ""));
        if (tests && result.at("status") != "passed")
            reasons.push_back(result.value("reason", "At least one case failed"));
        Json row = {{"name", c.name},
                    {"sourceId", hash(digests(c.files).dump())},
                    {"changed", c.changed},
                    {"protected", c.protected_edits},
                    {"cases", cases},
                    {"exitCode", exit_code},
                    {"testStatus", result.at("status")},
                    {"scenarios", std::move(scenarios)}};
        for (auto key : {"target", "execution", "errorCode"})
            if (result.contains(key))
                row[key] = result.at(key);
        if (opts.semantic && tests) {
            if (prior.contains("calls") && result.contains("calls"))
                row["callChanges"] = Json::diff(prior.at("calls"), result.at("calls"));
            else {
                eligible = false;
                reasons.push_back(
                    "Missing requested semantic evidence: " +
                    result.value("semanticReason", prior.value("semanticReason", "")));
            }
        }
        if (c.alternative.active()) {
            row["dependency"] = c.alternative.evidence;
            auto coverage = review_coverage(prior, result, c.alternative.evidence);
            if (coverage.at("shared").empty()) {
                eligible = false;
                insufficient = true;
                reasons.push_back("No common selected test or call imported or included both "
                                  "reviewed implementations");
            }
            row["dependency"]["coverage"] = std::move(coverage);
        }
        row["status"] = eligible ? "eligible"
                        : (insufficient || !prior.contains("cases") || !result.contains("cases"))
                            ? "not-run"
                            : "rejected";
        if (c.alternative.active()) {
            row["dependency"]["behavior"] = eligible                        ? "passed"
                                            : row.at("status") == "not-run" ? "insufficient"
                                                                            : "failed";
        }
        row["reason"] = join(reasons, "\n");
        all = all && eligible;
        report["candidates"].push_back(std::move(row));
    }
    if (!o.out.empty())
        review_page(report, o.out);
    if (o.action == "apply" && all) {
        auto &edited = pool.at(0);
        if (edited.alternative.active()) {
            recheck_dependency(dir, record, base, edited.alternative);
            report["lockUpdated"] = true;
        } else {
            if (!base.contains("cx.lock") || base.at("cx.lock") != original_lock) {
                edited.files["cx.lock"] = original_lock;
                edited.changed.push_back("cx.lock");
                report["lockUpdated"] = true;
            }
            stage_dependencies(root);
        }
        try {
            apply_changes(root, base, edited, [&] {
                auto verify = opts;
                verify.semantic = false;
                verify.force = true;
                auto checked = evaluate(root, snapshot(root), verify, edited.alternative);
                bool ok = !tests || checked.at("status") == "passed";
                if (edited.alternative.active()) {
                    auto coverage = review_coverage(prior, checked, edited.alternative.evidence);
                    if (coverage != report.at("candidates").at(0).at("dependency").at("coverage"))
                        fail("change", "the selected tests reached different dependency inputs");
                    report["appliedCoverage"] = std::move(coverage);
                }
                report["appliedEvidence"] = checked;
                report["appliedCases"] = compare_cases(prior, checked, ok);
                report["appliedScenarios"] = calls.compare(prior, checked, ok);
                if (!ok)
                    fail("change", "verification in the destination workspace failed: " +
                                       checked.value("reason", "test failure"));
            });
            report["applied"] = true;
        } catch (const std::exception &e) {
            report["applyFailure"] = e.what();
            write(dir / ("review-" + nonce() + ".json"), report.dump(2) + "\n");
            throw;
        }
    }
    report["ok"] = all;
    report["exitCode"] = all ? 0 : 1;
    write(dir / ("review-" + nonce() + ".json"), report.dump(2) + "\n");
    if (o.json)
        std::cout << report.dump(2) << "\n";
    else {
        for (auto &item : report.at("candidates")) {
            std::cout << item.at("status").get<string>() << "  " << item.at("name").get<string>() << "  "
                 << item.at("changed").size() << " edits, " << item.at("cases").size() << " cases, "
                 << item.at("scenarios").size() << " frozen calls\n";
            if (item.at("reason") != "")
                std::cerr << item.at("reason").get<string>() << "\n";
        }
        if (report.at("applied").get<bool>())
            std::cout << "Applied to " << u8(root) << "\n";
    }
    return all ? 0 : 1;
}
} // namespace cx
