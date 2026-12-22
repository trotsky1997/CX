#include "cx.hpp"
#include "diagnostic.hpp"
#include "feedback.hpp"
#include "native_sources.hpp"
#include "cross.hpp"
#include "sdk.hpp"
#include "wasm.hpp"
#include "safety.hpp"
#include <algorithm>
#include <chrono>
#include <memory>
#include <map>

namespace cx {
string review_revision(const Path &root);
namespace {
Json select_fields(const Json &value, const Strings &keys) {
    Json result = Json::object();
    for (auto &key : keys)
        if (value.contains(key))
            result[key] = value.at(key);
    return result;
}
Json public_plan(const Plan &plan) {
    auto document = plan.data();
    for (auto &[id, item] : document["packages"].items()) {
        auto cfg = item.at("config");
        item["configSha256"] = hash(cfg.dump());
        item["config"] = select_fields(
            cfg, {"name", "version", "cpp", "platform", "exports", "requires", "features"});
        if (item.at("registry").is_object()) {
            auto &registry = item["registry"];
            item["registrySha256"] = hash(registry.dump());
            item.erase("registry");
        }
    }
    return document;
}
Json tests_digest(const Plan &plan, bool release) {
    Json data = Json::object();
    for (auto &id : plan.roots) {
        auto &root = plan.nodes.at(id);
        auto note = [&](const Path &file) {
            auto relative = u8(file.lexically_relative(plan.root));
            data[hash(id + "/" + relative)] = file_hash(file);
        };
        auto dir = root.dir / "tests";
        if (fs::is_directory(dir)) {
            if (fs::is_symlink(dir))
                fail("ci", "symlinked tests directory");
            for (auto &entry : fs::recursive_directory_iterator(dir)) {
                if (fs::is_symlink(entry.path()))
                    fail("ci", "symlink in the test input tree");
                if (entry.is_regular_file())
                    note(entry.path());
            }
        }
        if (root.cfg.contains("native") && root.cfg.at("native").at("kind") == "test")
            for (auto &file : native_sources(root.cfg.at("native"), release).get<Strings>())
                note(local(plan.root, file, "native test"));
    }
    return data;
}
Json ci_diff(const Json &previous, const Json &current) {
    if (previous.value("format", "") != "cx-ci/1")
        fail("ci", "invalid comparison report");
    Json result = Json::object();
    for (auto field : {"target", "host", "compiler", "hostCompiler", "sdk", "lockSha256",
                       "selection", "profile", "checked", "safety", "execution"}) {
        auto a = previous.value(field, Json(nullptr)), b = current.value(field, Json(nullptr));
        if (a != b)
            result["environment"][field] = {{"before", a}, {"after", b}};
    }
    for (auto category : {"tests", "testSources", "artifacts", "packages", "scenarios"}) {
        auto a = previous.value(category, Json::object()),
             b = current.value(category, Json::object());
        for (auto &[id, prior] : a.items()) {
            if (!b.contains(id))
                result[category][id] = "removed";
            else if (prior != b.at(id))
                result[category][id] = "changed";
        }
        for (auto &[id, _] : b.items())
            if (!a.contains(id))
                result[category][id] = "added";
    }
    return result;
}
bool weaker_policy(const Json &previous, const Json &current) {
    if (previous.contains("reviewSha256") &&
        previous.at("reviewSha256") != current.value("reviewSha256", ""))
        return true;
    auto before = previous.value("rules", Json::object());
    auto after = current.value("rules", Json::object());
    auto grants = [](const Json &item) {
        auto unsafe = item.value("unsafe", "explicit");
        return unsafe == "forbid" ? 0 : unsafe == "categorized" ? 1 : 2;
    };
    for (auto &[id, prior] : before.items()) {
        if (!after.contains(id))
            return true;
        auto &now = after.at(id);
        if ((prior.at("mode") == "verified" && now.at("mode") != "verified") ||
            (prior.at("guarantee") == "portable" && now.at("guarantee") != "portable") ||
            grants(now) > grants(prior))
            return true;
        for (auto name : {"deny_new_unsafe", "deny_unreviewed_unsafe", "require_safety_comment"})
            if (prior.value(name, false) && !now.value(name, false))
                return true;
        if (prior.contains("max_unsafe_blocks") &&
            (!now.contains("max_unsafe_blocks") ||
             now.at("max_unsafe_blocks") > prior.at("max_unsafe_blocks")))
            return true;
        if (prior.contains("reviewSha256") &&
            prior.at("reviewSha256") != now.value("reviewSha256", ""))
            return true;
    }
    return false;
}
void diagnostic_rows(Json &rows, const Json &messages, const string &stage, const Path &root) {
    if (!messages.is_array())
        return;
    for (auto &diagnostic : messages) {
        auto row =
            select_fields(diagnostic, {"line", "column", "code", "severity", "rule", "check"});
        row["stage"] = stage;
        auto label = diagnostic.value("source", diagnostic.value("file", ""));
        if (!label.empty()) {
            auto file = path(label);
            if (file.is_absolute())
                label = inside(root, file) ? u8(file.lexically_relative(root)) : "<external>";
            else if (label.contains(".."))
                label = u8(file.filename());
            row["file"] = label;
        }
        row["diagnosticSha256"] = hash(diagnostic.dump());
        rows.push_back(std::move(row));
    }
}
} // namespace

int ci_run(const Options &o) {
    Feedback feedback;
    if (!o.feedback_summary.empty())
        return summarize_feedback(o);
    if (o.ci_feedback && o.replays.size() != 1)
        fail("ci", "--feedback needs exactly one pinned --scenario");
    if (o.no_run && !o.arg.empty())
        fail("ci", "--build-only cannot replay frozen tests");
    if (o.no_run && !o.replays.empty())
        fail("ci", "--build-only cannot satisfy required scenarios");
    Options request = o;
    request.locked = true;
    // ci uses --frozen-id, not a --tag filter for the test runner.
    request.tag.clear();
    Project project(fs::current_path());
    const auto &root = project.root;
    Path out = o.out.empty() ? local(root, ".cx/ci/" + nonce(), "ci output")
                             : fs::weakly_canonical(fs::absolute(path(o.out)));
    if (fs::exists(out) || fs::is_symlink(out))
        fail("ci", "choose a new evidence directory");
    auto lock = root / "cx.lock";
    if (!fs::is_regular_file(lock) || fs::is_symlink(lock))
        fail("locked",
             "prepare a committed cx.lock with cx lock --dev and the desired member selection");
    auto lock_id = file_hash(lock);
    Json older;
    if (!o.baseline.empty()) {
        auto p = fs::canonical(path(o.baseline)) / "report.json";
        if (fs::is_symlink(p) || !fs::is_regular_file(p) || fs::file_size(p) > 32 * 1024 * 1024)
            fail("ci", "invalid baseline report");
        auto bytes = read(p);
        auto digest = hash(bytes);
        auto files = p.parent_path() / "files.json";
        if (!o.expected.empty() && digest != o.expected)
            fail("ci", "baseline report does not match --report-sha256");
        if (!fs::is_regular_file(files) || fs::is_symlink(files) ||
            fs::file_size(files) > 32 * 1024 * 1024 ||
            Json::parse(read(files)).at("report.json") != digest)
            fail("ci", "baseline report digest does not match files.json");
        older = Json::parse(bytes);
        if (older.value("format", "") != "cx-ci/1" || older.value("status", 1) != 0)
            fail("ci", "comparison requires a previous successful cx ci directory");
    }
    fs::create_directories(out.parent_path());
    auto stage = out.parent_path() / (".cx-ci-" + nonce());
    if (!fs::create_directory(stage))
        fail("ci", "cannot reserve staging directory");
    struct Cleanup {
        Path path;
        ~Cleanup() {
            std::error_code e;
            if (!path.empty())
                fs::remove_all(path, e);
        }
    } temp{stage};
    fs::permissions(stage, fs::perms::owner_all);
    Json details = {{"steps", Json::array()},
                    {"units", Json::array()},
                    {"diagnostics", Json::array()},
                    {"tests", Json::object()}};
    auto target = o.target.empty() ? host().id : o.target;
    auto selection = o.workspace ? "workspace" : o.selector.empty() ? project.current : o.selector;
    Json report = {{"format", "cx-ci/1"},
                   {"host", host().id},
                   {"target", target},
                   {"execution", target_runner(target)},
                   {"selection", selection},
                   {"profile", o.release ? "release" : "dev"},
                   {"sdk", active_sdk()},
                   {"lockSha256", lock_id},
                   {"packages", Json::object()},
                   {"artifacts", Json::object()},
                   {"tests", Json::object()},
                   {"scenarios", Json::object()},
                   {"checked",
                    {{"locked", true},
                     {"offline", o.offline},
                     {"tests", !o.no_run},
                     {"lint", o.ci_lint},
                     {"sandbox", o.isolated},
                     {"strict", o.strict},
                     {"denyWarnings", o.strict || o.deny_warnings},
                     {"pinnedSafetyReview", !o.safety_digest.empty()},
                     {"asan", o.asan},
                     {"ubsan", o.ubsan},
                     {"tsan", o.tsan}}}};
    if (o.record_baseline)
        report["mode"] = "record-baseline";
    int status = 0;
    auto record = [&](const string &label, int code) {
        if (code)
            status = 1;
        report["stages"][label] = code;
        cerr << "      CI  " << label << (code ? " failed" : " passed") << "\n";
    };
    auto execute = [&](const string &cmd, Options opt, bool first = false) -> Json {
        auto arg = forward(opt, cmd);
        if (cmd == "test")
            arg.push_back("--observe");
        if (cmd == "fmt")
            arg.push_back("--check");
        else if (cmd != "scenario" && std::find(arg.begin(), arg.end(), "--json") == arg.end())
            arg.push_back("--json");
        if (opt.channel_preview)
            arg.insert(arg.begin(), "+preview");
        auto begin = std::chrono::steady_clock::now();
        auto result = run_process(this_exe(), arg, fs::current_path());
        auto micros = std::chrono::duration_cast<std::chrono::microseconds>(
                          std::chrono::steady_clock::now() - begin)
                          .count();
        auto name = cmd == "scenario" ? (first ? "feedback/" : "scenario/") + opt.label : cmd;
        details["steps"].push_back(
            {{"stage", name}, {"status", result.status}, {"timeUs", micros}});
        record(name, result.status);
        auto doc = cmd == "fmt" ? Json(nullptr) : Json::parse(result.out, nullptr, false);
        if (o.ci_feedback && cmd == "scenario")
            feedback.observe(project, doc, result.status, first);
        if (doc.is_object() && doc.contains("diagnostics") && doc.at("diagnostics").is_array()) {
            // Store just the allow-listed coordinates, category and digest.
            // Source, template arguments and user messages stay out of CI evidence.
            diagnostic_rows(details["diagnostics"], doc.at("diagnostics"), name, root);
            if (result.status && !o.json && cmd == "check")
                print_diagnostics(doc.at("diagnostics"));
        } else
            diagnostic_rows(details["diagnostics"], compiler_messages(result.err), name, root);
        if (result.status && !result.err.empty())
            cerr << result.err;
        if (cmd == "fmt")
            return nullptr;
        if (!doc.is_object()) {
            if (!result.status)
                fail("ci", cmd + " returned no data");
            return nullptr;
        }
        return doc;
    };
    try {
        string revision;
        std::map<Path, string> compiled;
        if (o.ci_feedback) {
            feedback.begin(project, o);
            auto settings = request;
            settings.selector.clear();
            settings.workspace = false;
            settings.label = o.replays.front();
            settings.json = true;
            settings.isolated = true;
            execute("scenario", settings, true);
        }
        if (!o.arg.empty()) {
            revision = review_revision(root);
            auto options = request;
            if (!options.workspace && options.selector.empty())
                options.selector = project.current;
            auto args = forward(options, "change");
            args.insert(args.begin() + 1, {"compare", o.arg});
            args.push_back("--json");
            if (!o.tag.empty())
                args.insert(args.end(), {"--require-id", o.tag});
            if (options.channel_preview)
                args.insert(args.begin(), "+preview");
            auto checked = run_process(this_exe(), args, fs::current_path());
            auto data = Json::parse(checked.out, nullptr, false);
            if (data.is_object() && data.contains("baselineId") &&
                data.at("candidates").size() == 1) {
                const auto &result = data.at("candidates").at(0);
                report["frozen"] = {{"id", data.at("baselineId")},
                                    {"source", result.at("sourceId")},
                                    {"status", result.at("status")},
                                    {"edits", result.at("changed").size()},
                                    {"excludedEdits", result.at("protected").size()},
                                    {"cases", result.at("cases").size()},
                                    {"testsRequired", data.value("testsRequired", true)},
                                    {"scenarios", result.value("scenarios", Json::object()).size()}};
            }
            if (checked.status || !report.contains("frozen") ||
                report.at("frozen").at("status") != "eligible" ||
                report.at("frozen").at("source") != revision) {
                record("frozen", 1);
                if (!checked.err.empty())
                    cerr << checked.err;
                fail("frozen", "the current tree did not pass the original frozen criteria");
            }
            record("frozen", 0);
        }
        auto inspection = request;
        inspection.command = "plan";
        inspection.dev_dependencies = !o.no_run;
        auto selected = plans(project, inspection).at(0);
        if (!selected.issues.empty())
            fail("plan", join(selected.issues, "\n"));
        auto plan = public_plan(selected);
        auto &safety = report["safety"];
        safety = describe_checks(selected, request);
        report["checked"]["semanticSafety"] = safety.at("semanticChecks");
        if (!o.safety_baseline.empty()) {
            auto input = fs::absolute(path(o.safety_baseline));
            if (fs::is_symlink(input) || !fs::is_regular_file(input))
                fail("safety", "missing safety review");
            request.safety_digest = file_hash(input);
            if (!o.safety_digest.empty() && request.safety_digest != o.safety_digest)
                fail("safety", "safety review does not match --safety-baseline-sha256");
            safety["reviewSha256"] = request.safety_digest;
        }
        if (older.is_object() && older.contains("safety") &&
            weaker_policy(older.at("safety"), safety)) {
            record("weakened/safety", 1);
            fail("safety", "safety policy or reviewed unsafe regions changed since the baseline");
        }
        if (!o.no_run)
            report["testSources"] = tests_digest(selected, o.release);
        for (auto &[key, item] : plan.at("packages").items())
            report["packages"][key] = item.at("configSha256");
        write(stage / "plan.json", plan.dump(2) + "\n");
        record("plan", 0);
        execute("fmt", request);
        execute("check", request);
        if (o.ci_lint) {
            auto lint = request;
            lint.strict = true;
            lint.compiler.clear();
            execute("lint", lint);
        }
        if (report.at("stages").at("check") == 0) {
            auto build = execute("build", request);
            if (build.is_object() && report.at("stages").at("build") == 0) {
                report["compiler"] = build.at("compiler");
                if (build.contains("hostCompiler"))
                    report["hostCompiler"] = build.at("hostCompiler");
                details["timings"] = build.value("timings", Json::object());
                for (auto &unit : build.at("units")) {
                    auto summary = select_fields(unit, {"package", "module", "key", "sourceSha256",
                                                        "cached", "microseconds", "executionRole"});
                    auto input = path(unit.at("source"));
                    if (!fs::is_regular_file(input) ||
                        file_hash(input) != unit.at("sourceSha256").get<string>())
                        fail("stale", "source changed during CI build");
                    auto [previous, inserted] =
                        compiled.emplace(input, unit.at("sourceSha256").get<string>());
                    if (!inserted && previous->second != unit.at("sourceSha256").get<string>())
                        fail("stale", "a source changed between builds");
                    summary["source"] = inside(root, input) ? u8(input.lexically_relative(root))
                                                            : u8(input.filename());
                    if (unit.contains("object")) {
                        auto object = path(unit.at("object"));
                        if (fs::is_regular_file(object))
                            summary["objectSha256"] = file_hash(object);
                    }
                    details["units"].push_back(summary);
                }
                if (build.contains("outputs"))
                    for (auto &[id, file] : build.at("outputs").items()) {
                        auto binary = path(file);
                        if (!inside(root / ".cx", binary) || fs::is_symlink(binary) ||
                            !fs::is_regular_file(binary))
                            fail("ci", "unexpected product path");
                        auto digest = file_hash(binary);
                        report["artifacts"][id] = {{"sha256", digest},
                                                   {"bytes", fs::file_size(binary)}};
                        if (o.ci_artifacts) {
                            auto destination =
                                local(stage, "artifacts/" + id + "/" + u8(binary.filename()),
                                      "CI artifact");
                            fs::create_directories(destination.parent_path());
                            fs::copy_file(binary, destination);
                            if (file_hash(destination) != digest)
                                fail("stale", "artifact changed while collecting CI evidence");
                        }
                    }

                if (!o.no_run) {
                    auto tests = execute("test", request);
                    if (tests.is_object()) {
                        if (tests.value("skipped", 0) > 0)
                            record("test-coverage", 1);
                        for (auto &[id, item] : tests.at("cases").items()) {
                            report["tests"][id] =
                                select_fields(item, {"contractId", "status", "programId"});
                            report["tests"][id]["inputsSha256"] =
                                hash(item.value("inputs", Json::object()).dump());
                            auto data = select_fields(
                                item, {"elapsedMs", "status", "violation", "evidence"});
                            auto measured =
                                select_fields(item.value("observation", Json::object()),
                                              {"peakExtraBytes", "allocationCount",
                                               "allocatedBytes", "remainingBytes", "copiedBytes",
                                               "blockingCallCount", "testBinaryBytes"});
                            if (item.contains("resourceChecks")) {
                                data["resourceChecks"] = item.at("resourceChecks");
                                report["tests"][id]["resourceChecks"] = item.at("resourceChecks");
                            }
                            for (auto &[k, v] : measured.items())
                                if (v.is_number_unsigned()) {
                                    data[k] = v;
                                    report["tests"][id][k] = v;
                                }
                            if (item.contains("peakComparison")) {
                                auto prior = older.is_object()
                                                 ? older.at("tests").value(id, Json::object())
                                                 : Json::object();
                                string verdict =
                                    o.record_baseline ? "recorded" : "missing-baseline";
                                if (prior.contains("peakExtraBytes") &&
                                    prior.at("peakExtraBytes").is_number_unsigned() &&
                                    data.contains("peakExtraBytes") &&
                                    older.at("target") == target &&
                                    older.at("profile") == report.at("profile") &&
                                    older.at("host") == report.at("host") &&
                                    older.at("sdk") == report.at("sdk") &&
                                    older.at("compiler") == report.at("compiler") &&
                                    older.at("execution") == report.at("execution") &&
                                    prior.value("contractId", "") ==
                                        item.at("contractId").get<string>() &&
                                    prior.value("inputsSha256", "") ==
                                        report["tests"][id]["inputsSha256"].get<string>() &&
                                    older.at("checked").at("asan") == o.asan &&
                                    older.at("checked").at("ubsan") == o.ubsan &&
                                    older.at("checked").at("tsan") == o.tsan &&
                                    older.at("checked").at("sandbox") == o.isolated) {
                                    auto now = data.at("peakExtraBytes").get<uint64_t>();
                                    auto before = prior.at("peakExtraBytes").get<uint64_t>();
                                    auto limit = item.at("contract")
                                                     .at("budget")
                                                     .at("peakIncreaseBytes")
                                                     .get<uint64_t>();
                                    verdict = (now <= before || now - before <= limit) ? "passed"
                                                                                       : "exceeded";
                                }
                                data["peakComparison"] = verdict;
                                report["tests"][id]["peakComparison"] = verdict;
                                if (verdict == "recorded")
                                    cerr << "  Sample  " << id
                                         << " peak measured, no relative comparison\n";
                                else if (verdict != "passed") {
                                    record("budget/" + id, 1);
                                    cerr << "cx[budget] " << id << " " << verdict << "\n";
                                }
                            }
                            details["tests"][id] = std::move(data);
                        }
                    }
                }
                for (auto &id : o.replays) {
                    auto settings = request;
                    settings.selector.clear();
                    settings.workspace = false;
                    settings.label = id;
                    settings.json = true;
                    if (o.ci_feedback)
                        settings.isolated = true;
                    auto event = execute("scenario", settings);
                    if (event.is_object()) {
                        report["scenarios"][id] =
                            select_fields(event, {"program", "status", "exitCode",
                                                  "constantMatchesRuntime", "contractId"});
                        if (event.value("status", "") != "passed") {
                            record("assert/" + id, 1);
                            cerr << "cx[ci] scenario " << id << " has no successful assertion\n";
                        }
                    }
                }
            }
        }
        if (!request.safety_baseline.empty() &&
            file_hash(fs::absolute(path(request.safety_baseline))) != request.safety_digest)
            fail("stale", "safety review changed during CI");
        if (file_hash(lock) != lock_id)
            fail("stale", "cx.lock changed during CI");
        if (!o.no_run && tests_digest(selected, o.release) != report.at("testSources"))
            fail("stale", "test code changed during CI");
        if (!revision.empty() && review_revision(root) != revision)
            fail("stale", "workspace changed during frozen review");
        Project fresh(fs::current_path());
        if (public_plan(plans(fresh, inspection).at(0)) != plan)
            fail("stale", "selection changed during CI");
        for (auto &[f, digest] : compiled) {
            if (!fs::is_regular_file(f) || file_hash(f) != digest)
                fail("stale", "a compiled unit changed during CI");
        }
    } catch (const Error &e) {
        if (o.ci_feedback)
            feedback.blocked(e.code);
        record("error/" + e.code, 1);
        cerr << "cx[" << e.code << "] " << e.what() << "\n";
    } catch (const std::exception &e) {
        if (o.ci_feedback)
            feedback.blocked("collect");
        record("error/collect", 1);
        cerr << "cx[ci] " << e.what() << "\n";
    }
    if (older.is_object()) {
        auto comparison = ci_diff(older, report);
        if (older.at("selection") != selection || older.at("target") != target)
            record("different-scope", 1);
        else {
            for (auto group : {"tests", "scenarios", "testSources"})
                if (comparison.contains(group))
                    for (auto &[id, change] : comparison.at(group).items()) {
                        if (change == "removed") {
                            record("unverified/" + id, 1);
                            continue;
                        }
                        if (change != "changed")
                            continue;
                        auto &before = older.at(group).at(id);
                        auto &after = report.at(group).at(id);
                        if (string(group) == "testSources" ||
                            before.value("contractId", "") != after.value("contractId", "") ||
                            before.value("inputsSha256", "") != after.value("inputsSha256", ""))
                            record("criteria/" + id, 1);
                    }
            for (auto &[field, required] : older.at("checked").items())
                if (required == true && !report.at("checked").value(field, false))
                    record("weakened/" + field, 1);
            if (older.contains("frozen") &&
                (!report.contains("frozen") ||
                 older.at("frozen").at("id") != report.at("frozen").at("id")))
                record("changed-baseline", 1);
        }
        write(stage / "comparison.json", comparison.dump(2) + "\n");
    }
    if (o.ci_feedback && !feedback.finish(project, o, report, status))
        record("feedback-validation", 1);
    report["status"] = status;
    write(stage / "details.json", details.dump(2) + "\n");
    write(stage / "report.json", report.dump(2) + "\n");
    Json files = Json::object();
    for (auto &entry : fs::recursive_directory_iterator(stage)) {
        if (fs::is_symlink(entry.path()))
            fail("ci", "unexpected symlink in evidence");
        if (entry.is_regular_file())
            files[u8(entry.path().lexically_relative(stage))] = file_hash(entry.path());
    }
    write(stage / "files.json", files.dump(2) + "\n");
    if (fs::exists(out) || fs::is_symlink(out))
        fail("ci", "output directory already exists");
    fs::rename(stage, out);
    temp.path.clear();
    save_snapshot(root, "ci/latest", report);
    if (!status)
        save_snapshot(root, "ci/success", report);
    if (o.json)
        cout << report.dump(2) << "\n";
    cerr << "      CI  "
         << (status              ? "failed"
             : o.record_baseline ? "recorded"
                                 : "passed")
         << "  " << u8(out) << "\n";
    return status;
}
} // namespace cx
