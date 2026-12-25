// SPDX-License-Identifier: Apache-2.0
#include "review_scenarios.hpp"
#include "review_dependencies.hpp"
#include "scenario.hpp"
#include "../support/cx/criteria.hpp"
#include <algorithm>
#include <regex>

namespace cx {
namespace {
constexpr size_t sample_limit = 256 * 1024 * 1024;
constexpr size_t contract_limit = 1024 * 1024;
constexpr size_t scenario_limit = 32;

Path regular(const Path &root, const string &key, size_t limit) {
    auto file = local(root, key, "frozen input");
    if (file != root / path(key) || fs::is_symlink(file) || !fs::is_regular_file(file) ||
        fs::file_size(file) > limit)
        fail("integrity", "missing, linked or oversized frozen input: " + key);
    return file;
}
Json descriptor(const Path &folder, const string &file, const string &name) {
    auto spec = Json::parse(read(regular(folder, file, contract_limit)));
    check_scenario(spec);
    if (spec.at("name") != name || !spec.contains("expected"))
        fail("change", "freeze a matching scenario with an independent --expect: " + name);
    return spec;
}
Json identity(const Json &spec) {
    auto files = spec.value("inputs", Json::object());
    return {{"contractId", hash(spec.dump())}, {"package", spec.at("package")},
            {"target", spec.at("target")},     {"evaluation", spec.value("evaluation", "runtime")},
            {"inputs", files.size()},          {"inputId", hash(files.dump())}};
}
string relative(const Json &record, const Json &spec, const string &name) {
    const auto &pkg = record.at("plan").at("packages").at(spec.at("package").get<string>());
    auto prefix = pkg.at("path").get<string>();
    return prefix == "." ? name : prefix + "/" + name;
}
void compatible(const Json &spec, const Json &record, const Plan &plan, const Options &opts,
                const Json &requests) {
    const auto alias = spec.at("package").get<string>();
    if (std::find(plan.roots.begin(), plan.roots.end(), alias) == plan.roots.end() ||
        spec.at("target") != plan.target.id ||
        spec.at("compiler") != record.at("compiler").at("family") ||
        spec.at("cpp") != plan.nodes.at(alias).cfg.at("cpp"))
        fail("change", "the saved scenario must select a frozen package and toolchain");
    // Recreate the call's lock request, including whether the original caller
    // explicitly selected a compiler or C++ standard. A stale old lock entry
    // may not redirect a call to different releases from the test baseline.
    auto request = opts;
    request.compiler =
        spec.value("defaultCompiler", false) ? "" : spec.at("compiler").get<string>();
    request.cpp = spec.value("defaultCpp", false) ? 0 : spec.at("cpp").get<int>();
    request.features = spec.value("features", Strings{});
    request.experiment = spec.value("experiment", "");
    request.channel_preview = spec.value("preview", false);
    const auto key = request_key(plan.target, {alias}, request);
    const auto selected = request_key(plan.target, {alias}, opts);
    if (!requests.contains(key) || !requests.contains(selected) ||
        requests.at(selected) != requests.at(key))
        fail("change", "freeze with the same compiler, C++ mode and features as the pinned call");
}
void account(size_t &total, size_t count) {
    if (count > sample_limit - total)
        fail("change", "frozen scenario samples exceed 256 MiB");
    total += count;
}
} // namespace

void freeze_scenarios(const Plan &plan, const Options &opts, const Path &dir, const Tree &source,
                      Json &record) {
    if (opts.replays.empty())
        return;
    if (!opts.runtime.empty() && opts.runtime != "auto")
        fail("change", "pinned calls currently require automatic runtime selection");
    if (opts.replays.size() > scenario_limit)
        fail("change", "freeze up to 32 scenarios at once");
    auto lock = Json::parse(record.at("testLock").get_ref<const string &>());
    record["scenarios"] = Json::object();
    auto &criteria = record["scenarios"];
    size_t total = 0;
    std::set<string> saved;
    for (const auto &name : opts.replays) {
        if (criteria.contains(name))
            fail("change", "duplicate frozen scenario: " + name);
        auto spec = descriptor(scenario_directory(plan.root, name), "scenario.json", name);
        compatible(spec, record, plan, opts, lock.at("requests"));
        const auto &pkg = plan.nodes.at(spec.at("package").get<string>()).dir;
        auto inputs = scenario_inputs(pkg, spec.value("inputs", Json::object()), {});
        for (const auto &[file, digest] : inputs.items()) {
            auto key = relative(record, spec, file);
            if (!saved.insert(key).second)
                continue;
            if (source.contains(key)) {
                if (hash(source.at(key)) != digest.get_ref<const string &>())
                    fail("integrity", "sample changed during freeze: " + key);
                continue;
            }
            auto input = regular(pkg, file, sample_limit);
            account(total, fs::file_size(input));
            auto contents = read(input);
            if (hash(contents) != digest.get_ref<const string &>())
                fail("integrity", "sample changed during freeze: " + key);
            auto blob = dir / "samples" / digest.get<string>();
            if (!fs::exists(blob))
                write(blob, contents);
        }
        write(dir / "contracts" / (name + ".json"), spec.dump() + "\n");
        criteria[name] = identity(spec);
    }
}

FrozenScenarios::FrozenScenarios(const Path &dir, const Json &record, const Tree &source) {
    if (!record.contains("scenarios")) {
        if (!record.value("testsRequired", true))
            fail("integrity", "no frozen criteria");
        return;
    }
    const auto &criteria = record.at("scenarios");
    if (!criteria.is_object() || criteria.empty() || criteria.size() > scenario_limit)
        fail("integrity", "invalid frozen scenario list");
    size_t total = 0;
    for (const auto &[name, meta] : criteria.items()) {
        // Validate the name before deriving even a read-only path.
        scenario_directory(dir, name);
        auto spec = descriptor(dir, "contracts/" + name + ".json", name);
        if (identity(spec) != meta)
            fail("integrity", "frozen call contract changed: " + name);
        auto inputs = spec.value("inputs", Json::object());
        for (const auto &[file, digest] : inputs.items()) {
            auto key = relative(record, spec, file);
            auto id = digest.get<string>();
            static const std::regex sha256("[0-9a-f]{64}");
            if (!std::regex_match(id, sha256))
                fail("integrity", "invalid frozen sample identifier");
            if (!source.contains(key) && !samples.contains(key)) {
                auto blob = regular(dir, "samples/" + id, sample_limit);
                account(total, fs::file_size(blob));
                samples[key] = read(blob);
            }
            if (hash(source.contains(key) ? source.at(key) : samples.at(key)) != id)
                fail("integrity", "frozen sample changed: " + key);
        }
        contracts.emplace(name, std::move(spec));
    }
}

Json FrozenScenarios::run(const Tree &source, const Json &record, const Path &store,
                          const Options &opts, const string &lock, bool trace_inputs) const {
    Json results = Json::object();
    if (contracts.empty())
        return results;
    // Run in a private copy, never in the test process's mutable checkout or
    // the destination's live scenario directory. Reuse compilation within a
    // candidate. Every call rechecks its inputs before and after execution.
    Temp trial;
    stage(source, trial.dir);
    stage(samples, trial.dir);
    write(trial.dir / "cx.lock", lock);
    stage_packages(store, trial.dir);
    for (const auto &[name, spec] : contracts) {
        const auto contract = hash(spec.dump());
        auto &result = results[name];
        result = {{"contractId", contract}, {"status", "not-run"}};
        auto folder = scenario_directory(trial.dir, name);
        write(folder / "scenario.json", spec.dump() + "\n");
        Strings args = {"evidence", "scenario",
                        "replay",
                        name,
                        "--json",
                        "--locked",
                        "--offline",
                        "--sandbox",
                        "--timeout",
                        std::to_string(opts.timeout ? opts.timeout : 15),
                        "-j",
                        std::to_string(opts.jobs)};
        if (opts.allow_tools)
            args.push_back("--allow-tools");
        auto response = run_process(this_exe(), args, trial.dir);
        auto facts = Json::parse(response.out, nullptr, false);
        result["exitCode"] = response.status;
        if (!facts.is_object() || facts.value("scenario", Json(nullptr)) != spec ||
            facts.value("contractId", "") != contract ||
            facts.value("compiler", Json(nullptr)) != record.at("compiler") ||
            facts.value("host", "") != record.at("host").get_ref<const string &>() ||
            !facts.value("sandbox", false) || facts.value("exitCode", -1) != 0 ||
            !facts.contains("actual") || !facts.contains("program")) {
            result["reason"] = "A completed sandboxed call with the frozen inputs is required";
            if (facts.is_object() && facts.contains("error") && facts.at("error").is_object())
                result["errorCode"] = facts.at("error").value("code", "scenario");
            continue;
        }
        // Only publish observations and binding evidence. Keep expressions,
        // sample bytes, child stdout and compiler errors in the private trial.
        for (auto key : {"program", "actual", "constant", "bindingStatus", "calls", "elapsedMs",
                         "constantMatchesRuntime", "sandbox", "profile", "binary"})
            if (facts.contains(key))
                result[key] = facts.at(key);
        if (trace_inputs)
            result["registryInputs"] =
                review_inputs(trial.dir, load_snapshot(trial.dir, "build"), facts);
        if (result.contains("calls"))
            for (auto &call : result.at("calls"))
                call.erase("expression");
        auto tolerance = spec.value("tolerance", 0.);
        bool pass = !response.status && facts.value("status", "") == "passed" &&
                    value_matches(facts.at("actual"), spec.at("expected"), tolerance);
        if (spec.value("evaluation", "") == "both")
            pass = pass && facts.contains("constant") &&
                   value_matches(facts.at("constant"), facts.at("actual"), tolerance);
        if (facts.contains("constant"))
            pass = pass && value_matches(facts.at("constant"), spec.at("expected"), tolerance);
        result["status"] = pass ? "passed" : "failed";
    }
    return results;
}

Json FrozenScenarios::compare(const Json &prior, const Json &now, bool &eligible) const {
    Json differences = Json::object();
    for (const auto &[name, spec] : contracts) {
        const auto &before = prior.at("scenarios").at(name);
        const auto &after = now.at("scenarios").at(name);
        auto &item = differences[name];
        item = {{"contractId", hash(spec.dump())},
                {"expected", spec.at("expected")},
                {"tolerance", spec.value("tolerance", 0.)},
                {"evaluation", spec.value("evaluation", "runtime")},
                {"baselineStatus", before.at("status")},
                {"status", after.at("status")},
                {"before", before},
                {"after", after},
                {"bindingVerdict", "unverified"}};
        if (before.at("status") == "not-run" || after.at("status") == "not-run") {
            item["status"] = "insufficient";
            eligible = false;
            continue;
        }
        if (after.at("status") != "passed")
            eligible = false;
        auto delta = call_delta(before, after);
        item["outputChanged"] = delta.at("actual").at("changed");
        item["bindingVerdict"] = delta.at("bindingVerdict");
        if (delta.at("constant").at("changed"))
            item["constantChanged"] = true;
    }
    return differences;
}
} // namespace cx
