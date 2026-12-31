#include "build_state.hpp"
#include <iostream>
#include "sandbox_paths.hpp"
#include "snapshot.hpp"
#include "output.hpp"
#include <chrono>
#include <algorithm>
#include <system_error>

namespace cx {
namespace {
struct Trial {
    Json facts = Json::object();
    Json stats = Json::object();
    bool success = true;
};
Json call(const Strings &args, const Path &exe, const Path &cwd, bool allow_failed_tests = false) {
    auto result = run_process(exe, args, cwd);
    auto data = Json::parse(result.out, nullptr, false);
    if (!result.err.empty())
        std::cerr << result.err;
    if (!data.is_object())
        fail("audit", "could not read a build report (exit " + std::to_string(result.status) +
                          ")\n" + result.err);
    if (result.status && (!allow_failed_tests || !data.contains("cases"))) {
        if (data.contains("error")) {
            internal::Failure issue(data.at("error").value("code", "audit"),
                                    data.at("error").value("message", "audit step failed"));
            if (data.value("diagnosticSchema", "") == "cx.diagnostics.v1" &&
                data.contains("diagnostics") && data.at("diagnostics").is_array())
                issue.diagnostics = std::move(data["diagnostics"]);
            throw issue;
        }
        fail("audit", "step failed\n" + result.out);
    }
    return data;
}
struct Audit {
    Path root, cache, box, scratch;
    Options opt;
    Json input;
    explicit Audit(const Project &p, const Options &o, const Path &staging)
        : root(p.root), cache(local(root, ".cx", "cache")), box(
#ifdef _WIN32
                                                                this_exe()
#else
                                                                tool("bwrap")
#endif
                                                                    ),
          scratch(staging / "scratch"), opt(o) {
        if (o.semantic && o.compiler != "clang")
            fail("audit", "--semantic requires --compiler clang");
        if (o.force)
            fail("audit",
                 "the first build must be incremental. Use --repair to rebuild discrepancies.");
        if (!o.out.empty() && (fs::exists(path(o.out)) || fs::is_symlink(path(o.out))))
            fail("audit", "--out requires a new directory");
        fs::create_directories(scratch);
    }
    void prepare() {
        auto args = forward(opt, "fetch");
        args.push_back("--json");
        call(args, this_exe(), fs::current_path());
        if (opt.include_tests) {
            args.push_back("--dev");
            call(args, this_exe(), fs::current_path());
        }
        input = digests(snapshot(root));
        opt.offline = opt.locked = true;
    }
    void validate() const {
        if (input != digests(snapshot(root)))
            fail("stale", "source, configuration, lock or test data changed during the audit");
    }
    Json step(const string &cmd, const Path &mounted, bool force) const {
        auto opts = opt;
        opts.force = force;
        opts.isolated = cmd == "test";
        auto args = forward(opts, cmd);
        if (opt.channel_preview)
            args.insert(args.begin(), "+preview");
        args.emplace_back("--json");
#ifdef _WIN32
        if (mounted != cache) {
            auto ns = u8(mounted.filename());
            if (!ns.starts_with("audit-") || mounted.parent_path() != cache)
                fail("audit", "invalid verification directory");
            args.insert(args.begin(), {"__trial", ns.substr(6)});
        }
        auto result = call(args, box, fs::current_path(), cmd == "test");
        if (mounted == cache)
            return result;
        bool native = result.contains("precompiledHeaders") || result.value("native", false);
        auto before = u8(mounted) + "/", after = u8(cache) + "/";
        if (!native)
            after += "b/";
        auto win_before = before, win_after = after;
        std::replace(win_before.begin(), win_before.end(), '/', '\\');
        std::replace(win_after.begin(), win_after.end(), '/', '\\');
        auto normalize = [&](auto &self, Json &v) -> void {
            if (v.is_structured()) {
                for (auto &item : v)
                    self(self, item);
                return;
            }
            if (!v.is_string())
                return;
            auto &s = v.get_ref<string &>();
            auto map = [&](const string &from, const string &to) {
                for (auto i = s.find(from); i != string::npos; i = s.find(from, i + to.size()))
                    s.replace(i, from.size(), to);
            };
            map(before, after);
            map(win_before, win_after);
            map(".cx/" + u8(mounted.filename()) + "/", native ? ".cx/" : ".cx/b/");
        };
        normalize(normalize, result);
        return result;
#else
        // Preserve all absolute paths, including __FILE__, debug information,
        // module identities and generated #include paths. Only the build state
        // and the compiler's temporary files are writable inside the mount.
        Strings shell = {"--die-with-parent",
                         "--unshare-net",
                         "--unshare-pid",
                         "--ro-bind",
                         "/",
                         "/",
                         "--proc",
                         "/proc",
                         "--dev",
                         "/dev"};
        mount_workspace_tmpfs(shell, {root, this_exe().parent_path(), opt.target_root});
        shell.insert(shell.end(), {"--bind", u8(mounted), u8(cache), "--bind", u8(scratch),
                                   u8(scratch), "--setenv", "TMPDIR", u8(scratch), "--chdir",
                                   u8(fs::current_path()), "--", u8(this_exe())});
        shell.insert(shell.end(), args.begin(), args.end());
        return call(shell, box, fs::current_path(), cmd == "test");
#endif
    }
    Trial evaluate(const Path &mounted, bool force) const {
        validate();
        Trial t;
        auto start = std::chrono::steady_clock::now();
        auto build = step("build", mounted, force);
        auto &facts = t.facts;
        t.stats = {{"compiled", build.at("compiled")},
                   {"cached", build.at("cached")},
                   {"unavailableDiagnostics", build.at("diagnosticScope").at("unavailableUnits")}};
        if (force && build.at("cached") != 0)
            fail("audit", "clean compilation reused actions unexpectedly");
        facts["compiler"] = build.at("compiler");
        facts["target"] = build.at("plan").at("target");
        facts["units"] = Json::object();
        facts["products"] = Json::object();
        facts["diagnostics"] = build.at("diagnostics");
        for (const auto &u : build.at("units")) {
            auto relative = path(u.at("object").get<string>()).lexically_relative(cache);
#ifdef _WIN32
            if (mounted != cache && u8(relative).starts_with("b/"))
                relative = path(u8(relative).substr(2));
#endif
            auto obj = local(mounted, u8(relative), "audit object");
            if (fs::is_symlink(obj) || !fs::is_regular_file(obj))
                fail("audit", "missing object " + u8(relative));
            auto id = u.at("group").get<string>() + "/" + u.at("label").get<string>();
            facts["units"][id] = {{"sourceSha256", u.at("sourceSha256")},
                                  {"objectSha256", file_hash(obj)},
                                  {"module", u.at("module")},
                                  {"imports", u.at("imports")},
                                  {"arguments", u.at("arguments")}};
        }
        for (auto &[name, link] : build.at("linkDetails").items())
            if (link.is_object())
                facts["products"][name] = link.at("outputSha256");
        if (facts.at("units").empty())
            fail("audit", "no compiled actions to compare");
        if (opt.semantic) {
            auto ast = step("inspect", mounted, force);
            if (ast.at("files").empty())
                fail("audit", "no semantic evidence was produced");
            for (auto field : {"calls", "symbols", "references", "files"})
                facts["semantic"][field] = ast.at(field);
            t.stats["semantic"] = ast.at("index");
        }
        if (opt.include_tests) {
            auto report = step("test", mounted, force);
            if (report.at("cases").empty() || report.at("skipped") != 0)
                fail("audit", "test execution did not cover all selected cases");
            t.success = report.at("failed") == 0;
            t.stats["passed"] = report.at("passed");
            t.stats["failed"] = report.at("failed");
            for (auto &[name, row] : report.at("cases").items()) {
                auto &test = facts["tests"][name];
                for (auto field : {"status", "arguments", "observation", "violation", "contractId",
                                   "stdoutSha256", "stderrSha256"})
                    if (row.contains(field))
                        test[field] = row.at(field);
            }
        }
        validate();
        t.stats["elapsedUs"] = std::chrono::duration_cast<std::chrono::microseconds>(
                                   std::chrono::steady_clock::now() - start)
                                   .count();
        t.stats["digest"] = hash(facts.dump());
        return t;
    }
};

Json first_delta(const Json &left, const Json &right) {
    // Ordered by producers before their downstream products.
    for (auto field :
         {"compiler", "target", "units", "diagnostics", "semantic", "products", "tests"}) {
        if (!left.contains(field) && !right.contains(field))
            continue;
        const auto &a = left.at(field), &b = right.at(field);
        if (a == b)
            continue;
        auto patch = Json::diff(a, b);
        auto edit = patch.at(0);
        auto path = edit.at("path").get<string>();
        auto ptr = Json::json_pointer(path);
        Json item = {{"section", field},
                     {"path", path},
                     {"op", edit.at("op")},
                     {"sectionChangeCount", patch.size()}};
        if (a.contains(ptr))
            item["incremental"] = a.at(ptr);
        if (b.contains(ptr))
            item["clean"] = b.at(ptr);
        return item;
    }
    return nullptr;
}
void save_trial(const Path &to, const string &label, const Trial &trial) {
    write(to / (label + ".json"), json_text(trial.facts));
}
} // namespace
int audit_build(const Project &project, const Options &opt) {
    Temp tmp;
    Audit audit(project, opt, tmp.dir);
    audit.prepare();
#ifdef _WIN32
    auto frozen = local(audit.cache, "audit-" + nonce(), "temporary verification state");
    if (!fs::create_directory(frozen))
        fail("audit", "workspace collision");
    struct Cleanup {
        Path dir;
        ~Cleanup() {
            std::error_code ec;
            fs::remove_all(dir, ec);
        }
    } cleanup{frozen};
    auto incremental = audit.evaluate(audit.cache, false);
    auto clean = audit.evaluate(frozen, true);
#else
    auto frozen = tmp.dir / "independent";
    fs::create_directories(frozen / ".cx");
    stage_packages(audit.cache / "store", frozen);
    auto incremental = audit.evaluate(audit.cache, false);
    auto clean = audit.evaluate(frozen / ".cx", true);
#endif
    auto diff = first_delta(incremental.facts, clean.facts);
    bool equivalent = diff.is_null();
    bool complete = incremental.stats.at("unavailableDiagnostics") == 0;
    bool ok = equivalent && complete && incremental.success && clean.success;
    Json report = {{"format", "cx-audit/1"},
                   {"schema", 1},
                   {"compiler", clean.facts.at("compiler")},
                   {"target", clean.facts.at("target")},
                   {"inputSha256", hash(audit.input.dump())},
                   {"scope",
                    {{"objectBytes", true},
                     {"linkedBytes", true},
                     {"compilerDiagnostics", true},
                     {"tests", opt.include_tests},
                     {"clangMainFileFacts", opt.semantic},
                     {"network", false},
                     {"isolatedCleanCache", true}}},
                   {"incremental", incremental.stats},
                   {"clean", clean.stats},
                   {"equivalent", equivalent},
                   {"diagnosticsComplete", complete},
                   {"firstDifference", diff}};
#ifdef _WIN32
    report["scope"]["compilerIsolation"] = "separate build state with locked offline inputs";
    report["scope"]["network"] = "offline resolution, compiler uses host permissions";
    if (opt.include_tests)
        report["scope"]["testIsolation"] = "Windows AppContainer";
#endif
    bool repair = (!equivalent || !complete) && opt.apply;
    Trial repaired;
    if (repair) {
        repaired = audit.evaluate(audit.cache, true);
        auto delta = first_delta(repaired.facts, clean.facts);
        ok = delta.is_null() && clean.success && repaired.success;
        report["repair"] = {
            {"build", repaired.stats}, {"equivalent", delta.is_null()}, {"firstDifference", delta}};
    }
    report["ok"] = ok;
    report["status"] = ok            ? (repair ? "repaired" : "passed")
                       : !equivalent ? "diverged"
                       : !complete   ? "incomplete"
                                     : "failed";
    report["exitCode"] = ok ? 0 : 1;
    if (!opt.out.empty() || !ok || repair) {
        auto to = opt.out.empty() ? local(audit.cache, "audits/" + nonce(), "audit evidence")
                                  : fs::absolute(path(opt.out));
        if (!fs::create_directories(to))
            fail("audit", "evidence directory exists");
        report["evidence"] = u8(to);
        save_trial(to, "incremental", incremental);
        save_trial(to, "clean", clean);
        if (repair)
            save_trial(to, "repaired", repaired);
        write(to / "inputs.json", json_text(audit.input));
        write(to / "report.json", json_text(report));
    }
    if (opt.json)
        std::cout << json_text(report);
    else {
        std::cout << "Audit " << report.at("status").get<string>() << "  "
             << incremental.stats.at("cached").dump() << " reused / " << clean.stats.at("compiled").dump()
             << " clean units\n";
        if (!diff.is_null())
            std::cout << "First difference  " << diff.at("section").get<string>()
                 << diff.at("path").get<string>() << "\n";
        if (report.contains("evidence"))
            std::cout << report.at("evidence").get<string>() << "\n";
    }
    return ok ? 0 : 1;
}
} // namespace cx
