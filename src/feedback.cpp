#include "feedback.hpp"
#include <iostream>
#include "feedback_policy.hpp"
#include "scenario.hpp"

#include <algorithm>
#include <set>

namespace cx {
string review_revision(const Path &);
namespace {
void expect(bool condition, const string &reason) {
    if (!condition)
        fail("feedback", reason);
}

Json facts(const Json &event) {
    Json result = Json::object();
    for (auto name : {"actual", "constant", "constantMatchesRuntime", "status", "exitCode"})
        if (event.contains(name))
            result[name] = event.at(name);
    return result;
}

bool digest(const string &s) {
    return s.size() == 64 && s.find_first_not_of("0123456789abcdef") == string::npos;
}

Json read_document(const Path &p) {
    expect(fs::is_regular_file(p) && !fs::is_symlink(p) && fs::file_size(p) <= (16U << 20),
           "expected a regular JSON document up to 16 MiB");
    auto data = Json::parse(read(p), nullptr, false);
    expect(data.is_object(), "expected a JSON object");
    return data;
}
} // namespace

long long Feedback::elapsed() const {
    return std::chrono::duration_cast<std::chrono::microseconds>(std::chrono::steady_clock::now() -
                                                                 start_)
        .count();
}

void Feedback::begin(const Project &project, const Options &o) {
    const auto &name = o.replays.front();
    id_ = name;
    revision_ = review_revision(project.root);
    auto folder = scenario_directory(project.root, name);
    spec_ = read_document(folder / "scenario.json");
    check_scenario(spec_);
    expect(spec_.at("name") == name && project.dirs.contains(spec_.at("package").get<string>()),
           "scenario and project do not match");
    expect(spec_.contains("expected") || spec_.value("evaluation", "") == "both",
           "pin an assertion or a dual evaluation before measuring feedback");
    auto selected = o.selector.empty() ? project.current : o.selector;
    expect(o.workspace || spec_.at("package") == selected,
           "the pinned scenario must exercise the selected package or use --workspace");
    expect(spec_.at("target") == (o.target.empty() ? host().id : o.target) &&
               spec_.value("release", false) == o.release,
           "match the pinned target and build profile when measuring feedback");
    contract_ = hash(spec_.dump());
    reference_ = scenario_reference(folder, spec_);
    if (reference_.is_object())
        reference_id_ = reference_.at("id").get<string>();
    scenario_inputs(project.dirs.at(spec_.at("package").get<string>()),
                    spec_.value("inputs", Json::object()), {});
}

void Feedback::unchanged(const Project &project) {
    try {
        auto folder = scenario_directory(project.root, id_);
        if (review_revision(project.root) != revision_ ||
            hash(read_document(folder / "scenario.json").dump()) != contract_ ||
            scenario_reference(folder, spec_) != reference_)
            fail("stale", "workspace, assertion or reference changed while measuring feedback");
        scenario_inputs(project.dirs.at(spec_.at("package").get<string>()),
                        spec_.value("inputs", Json::object()), {});
    } catch (...) {
        stale_ = true;
        throw;
    }
}

Json Feedback::observation(const Json &event, int code) const {
    if (!event.is_object() || !event.contains("actual") || event.value("exitCode", -1) != 0) {
        string reason = "no-observation";
        if (event.is_object() && event.contains("error") && event.at("error").is_object())
            reason = event.at("error").value("code", reason);
        return {{"status", "blocked"}, {"reason", reason}};
    }
    auto outcome = event.value("status", "");
    expect((!code && outcome == "passed") || (code && outcome == "failed"),
           "the assertion result does not match the exit status");
    expect(event.at("contractId") == contract_ && event.at("scenario") == spec_ &&
               event.value("sandbox", false) && digest(event.value("program", "")),
           "missing sandbox, program or contract evidence");
    return {{"status", outcome},
            {"program", event.at("program")},
            {"observationSha256", hash(facts(event).dump())}};
}

void Feedback::observe(const Project &project, const Json &event, int code, bool first) {
    unchanged(project);
    auto value = observation(event, code);
    if (!first) {
        validation_ = std::move(value);
        return;
    }
    auto state = value.at("status").get<string>();
    auto time = elapsed();
    value[state == "blocked" ? "reasonUs" : "readyUs"] = time;
    local_ = std::move(value);
    std::cerr << "Feedback  " << id_ << "  " << state << "  " << time << " us  "
         << revision_.substr(0, 12) << "\n"
         << std::flush;
}

void Feedback::blocked(const string &reason) {
    if (local_.is_null())
        local_ = {{"status", "blocked"}, {"reason", reason}, {"reasonUs", elapsed()}};
    if (validation_.is_null())
        validation_ = {{"status", "blocked"}, {"reason", reason}};
    stale_ |= reason == "stale";
}

namespace {
struct Assessment {
    Strings required;
    Json missing;
    feedback::Facts gate;
};

Assessment assess(const string &id, const Json &report, const Json &first, const Json &replay,
                  bool frozen, bool lint, bool stale, bool failed) {
    Strings required = {"plan", "fmt", "check", "build", "test", "scenario/" + id};
    if (frozen)
        required.emplace_back("frozen");
    if (lint)
        required.emplace_back("lint");
    Json missing = Json::array();
    const auto &stages = report.at("stages");
    for (auto &key : required)
        if (!stages.contains(key))
            missing.push_back(key);
    bool measured = first.contains("observationSha256") && replay.contains("observationSha256");
    bool disagree = measured && (first.at("observationSha256") != replay.at("observationSha256") ||
                                 first.at("program") != replay.at("program"));
    bool collected = !stages.contains("test-coverage");
    for (auto &[stage, code] : stages.items())
        if (stage.starts_with("error/") ||
            (stage != "scenario/" + id &&
             std::find(required.begin(), required.end(), stage) != required.end() && code != 0))
            collected = false;
    feedback::Facts gate{missing.empty(), collected, measured, stale, disagree, failed};
    return {std::move(required), std::move(missing), gate};
}
} // namespace

bool Feedback::finish(const Project &project, const Options &o, Json &report, int status) {
    if (local_.is_null() || validation_.is_null())
        blocked("not-run");
    if (local_.contains("readyUs") && !stale_) {
        try {
            unchanged(project);
        } catch (const std::exception &) {
            stale_ = true;
        }
    }
    auto [required, missing, gate] =
        assess(id_, report, local_, validation_, !o.arg.empty(), o.ci_lint, stale_, status != 0);
    bool measured = gate.observed, disagree = gate.diverged;
    bool complete = gate.complete();
    auto time = elapsed();
    string state = gate.status();
    Json full = {{"status", state},      {"complete", complete}, {"elapsedUs", time},
                 {"required", required}, {"missing", missing},   {"replay", validation_}};
    if (complete)
        full["finishedUs"] = time;
    Json doc = {{"format", "cx.feedback/1"},
                {"scenario", id_},
                {"workspaceSha256", revision_},
                {"contractId", contract_},
                {"local", local_},
                {"validation", full},
                {"preventedStale", stale_},
                {"disagreements", disagree ? 1 : 0}};
    if (!reference_id_.empty()) {
        const auto &prior = reference_.at("observation");
        auto expected = hash(facts(prior).dump());
        doc["handoff"] = {
            {"id", reference_id_},
            {"status", prior.at("status")},
            {"observationSha256", expected},
            {"failureReproduced", prior.at("status") == "failed" && measured &&
                                      local_.value("observationSha256", "") == expected &&
                                      !stale_ && !disagree}};
    }
    report["feedback"] = std::move(doc);
    return complete;
}
namespace {
struct Score {
    size_t handed{}, attempted{}, reproduced{}, stale{}, disagreements{}, unobserved{};
    std::uint64_t recovery{}, wrong{};

    void add(const Json &row, const Json &feedback, bool different_runner) {
        ++handed;
        bool reported = !feedback.is_null();
        bool matched = reported && feedback.at("handoff").at("failureReproduced").get<bool>();
        if (cx::feedback::count_reproduction(reported, different_runner, matched))
            ++reproduced;
        if (reported) {
            ++attempted;
            stale += feedback.at("preventedStale").get<bool>();
            disagreements += feedback.at("disagreements").get<unsigned>();
        }
        if (!row.contains("recoveryActions") || !row.contains("wrongConclusions")) {
            ++unobserved;
            return;
        }
        recovery += row.at("recoveryActions").get<std::uint64_t>();
        wrong += row.at("wrongConclusions").get<std::uint64_t>();
    }

    Json json() const {
        return {{"failures", handed},
                {"reported", attempted},
                {"reproduced", reproduced},
                {"independentRate", handed ? Json(double(reproduced) / handed) : Json(nullptr)},
                {"preventedStale", stale},
                {"disagreements", disagreements},
                {"missingObservations", unobserved},
                {"manualRecoveryActions", unobserved || !handed ? Json(nullptr) : Json(recovery)},
                {"wrongConclusions", unobserved || !handed ? Json(nullptr) : Json(wrong)}};
    }
};

void inspect_observation(const Json &row, const Json &stages, const string &key) {
    auto state = row.at("status").get<string>();
    if (state == "blocked") {
        expect(!row.contains("program") && !row.contains("observationSha256") &&
                   !row.value("reason", "").empty(),
               "blocked feedback needs a reason and cannot claim an observation");
        return;
    }
    expect((state == "failed" || state == "passed") && digest(row.value("program", "")) &&
               digest(row.value("observationSha256", "")) && stages.at(key).is_number_unsigned() &&
               (stages.at(key) == 0) == (state == "passed"),
           "a feedback observation does not match its recorded stage");
}

Json match_report(const Path &root, const Json &item) {
    auto location = local(root, item.at("report").get<string>(), "feedback report");
    expect(fs::is_regular_file(location) && !fs::is_symlink(location) &&
               fs::file_size(location) <= (32U << 20),
           "missing or oversized feedback report");
    auto bytes = read(location);
    expect(hash(bytes) == item.at("sha256").get<string>(), "feedback report digest mismatch");
    auto report = Json::parse(bytes);
    expect(report.at("format") == "cx-ci/1", "expected a cx-ci/1 report");
    auto &feedback = report.at("feedback");
    expect(feedback.at("format") == "cx.feedback/1" && feedback.contains("handoff"),
           "expected an imported failure in the report");
    auto &ref = feedback.at("handoff");
    expect(ref.at("id") == item.at("id") && ref.at("status") == "failed" &&
               digest(ref.at("observationSha256").get<string>()),
           "imported failure does not match this handoff");
    auto &first = feedback.at("local");
    auto &last = feedback.at("validation");
    auto &replay = last.at("replay");
    const auto &stages = report.at("stages");
    const auto id = feedback.at("scenario").get<string>();
    expect(!id.empty() && digest(feedback.value("workspaceSha256", "")) &&
               digest(feedback.value("contractId", "")) && stages.is_object() &&
               report.at("status").is_number_unsigned() && report.at("status") <= 1,
           "missing feedback identity or CI status");
    inspect_observation(first, stages, "feedback/" + id);
    inspect_observation(replay, stages, "scenario/" + id);
    const auto &early = first.at(first.at("status") == "blocked" ? "reasonUs" : "readyUs");
    const auto &elapsed = last.at("elapsedUs");
    expect(early.is_number_unsigned() && elapsed.is_number_unsigned() && early <= elapsed &&
               first.contains("readyUs") != first.contains("reasonUs"),
           "feedback timestamps are not ordered");
    const auto &steps = last.at("required");
    bool frozen =
        steps.is_array() && std::find(steps.begin(), steps.end(), "frozen") != steps.end();
    auto [required, missing, gate] =
        assess(id, report, first, replay, frozen || stages.contains("frozen"),
               report.at("checked").at("lint").get<bool>(),
               feedback.at("preventedStale").get<bool>(), report.at("status") != 0);
    expect(steps == Json(required) && last.at("missing") == missing &&
               last.at("complete") == gate.complete() && last.at("status") == gate.status() &&
               last.contains("finishedUs") == gate.complete() &&
               (!gate.complete() || last.at("finishedUs") == elapsed) &&
               feedback.at("disagreements") == int(gate.diverged) &&
               (gate.failed || (gate.complete() && first.at("status") == "passed")),
           "feedback verdict conflicts with its CI evidence");
    bool same =
        first.value("status", "") == "failed" && first.contains("readyUs") &&
        first.value("observationSha256", "") == ref.at("observationSha256").get<string>() &&
        replay.value("observationSha256", "") == ref.at("observationSha256").get<string>() &&
        replay.value("status", "") == "failed" && first.at("program") == replay.at("program") &&
        !feedback.at("preventedStale").get<bool>() && feedback.at("disagreements") == 0;
    expect(ref.at("failureReproduced") == same, "inconsistent reproduction evidence");
    expect(!same || report.at("status") != 0, "a reproduced failure cannot pass CI");
    return feedback;
}
} // namespace

int summarize_feedback(const Options &options) try {
    expect(!options.ci_feedback && options.replays.empty() && options.out.empty() &&
               options.baseline.empty() && options.arg.empty() && !options.no_run &&
               !options.ci_lint && !options.ci_artifacts && !options.record_baseline,
           "--feedback-summary reads a handoff list without running a CI job");
    auto source = fs::absolute(path(options.feedback_summary));
    auto batch = read_document(source);
    expect(batch.value("format", "") == "cx.feedback-batch/1" && batch.contains("failures") &&
               batch["failures"].is_array() && !batch["failures"].empty() &&
               batch["failures"].size() <= 4096,
           "provide 1 to 4096 handed-off failures");
    std::map<string, Score> kinds{{"pure", {}}, {"state", {}}, {"device", {}}};
    std::set<string> seen;
    Score all;
    for (const auto &item : batch.at("failures")) {
        expect(item.is_object(), "invalid handoff");
        auto id = item.value("id", ""), kind = item.value("kind", "");
        expect(digest(id) && seen.insert(id).second, "invalid or duplicate handoff id");
        expect(kinds.contains(kind), "unknown type of failure");
        auto origin = item.value("origin", ""), runner = item.value("runner", "");
        expect(!trim(origin).empty(), "set the originating runner name");
        Json feedback;
        if (item.contains("report")) {
            expect(!trim(runner).empty() && item.contains("sha256"),
                   "set the receiver and report digest");
            feedback = match_report(source.parent_path(), item);
        } else {
            expect(!item.contains("sha256"), "a report digest requires a report");
        }
        for (auto key : {"recoveryActions", "wrongConclusions"})
            if (item.contains(key))
                expect(item.contains("report") && item.at(key).is_number_unsigned() &&
                           item.at(key) <= 1000000000,
                       "expected a measured nonnegative count");
        expect(item.contains("recoveryActions") == item.contains("wrongConclusions"),
               "report both measured counts or leave them unknown");
        bool distinct = trim(origin) != trim(runner);
        all.add(item, feedback, distinct);
        kinds.at(kind).add(item, feedback, distinct);
    }
    Json by_kind = Json::object();
    for (const auto &[kind, score] : kinds)
        by_kind[kind] = score.json();
    Json summary = {{"format", "cx.feedback-summary/1"},
                    {"total", all.json()},
                    {"byKind", by_kind},
                    {"independence", "declared-runner-ids"}};
    if (options.json)
        std::cout << summary.dump(2) << "\n";
    else {
        std::cout << "Independent reproductions  " << all.reproduced << "/" << all.handed << "\n";
        for (const auto &[kind, score] : kinds)
            if (score.handed)
                std::cout << "  " << kind << "  " << score.reproduced << "/" << score.handed << "\n";
        std::cout << "Recovery actions  " << summary["total"]["manualRecoveryActions"].dump()
             << "\nWrong conclusions  " << summary["total"]["wrongConclusions"].dump()
             << "\nMissing observations  " << all.unobserved << "\n";
    }
    return 0;
} catch (const Json::exception &) {
    fail("feedback", "invalid feedback manifest or report, check the required fields and types");
}
} // namespace cx
