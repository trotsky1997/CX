#include "cx.hpp"
#include "manifest.hpp"
#include "snapshot.hpp"
#include "parallel.hpp"
#include <algorithm>
#include <regex>
#include <functional>
#include <sstream>

namespace cx {
namespace {
struct FormalSelection {
    std::set<string> manifests, proofs, packages;
    bool multi = false;
    bool enabled() const { return !manifests.empty(); }
};

// Derive editable proof paths solely from the trusted project. The candidate
// cannot change the obligation list, select a different package or opt out.
FormalSelection formal_selection(const Project &project, const Options &opts) {
    FormalSelection result;
    result.multi = project.multi;
    const auto &members = project.meta.at("workspace").at("members");
    size_t selected = 0;
    for (auto &[alias, dir] : project.dirs) {
        if (opts.workspace ? !members.contains(alias) : alias != opts.selector)
            continue;
        ++selected;
        auto cfg = read_manifest(dir);
        if (!cfg.contains("formal"))
            continue;
        const auto &settings = cfg.at("formal");
        auto folder = local(dir, settings.value("directory", "formal"), "formal.directory");
        auto manifest = local(folder, settings.value("manifest", "obligations.toml"),
                              "formal.manifest");
        result.manifests.insert(u8(manifest.lexically_relative(project.root)));
        result.proofs.insert(u8((folder / "Proofs.lean").lexically_relative(project.root)));
        result.packages.insert(cfg.at("package").at("name").get<string>());
    }
    if (result.enabled() && result.packages.size() != selected)
        fail("change", "formal review requires distinct enabled packages. Select one with -p");
    return result;
}

Json check_formal(const Path &dir, const Options &opts, const FormalSelection &selection,
                  bool untrusted) {
    Strings args{"formal", "check", "--locked", "--offline", "--fresh", "--json"};
    if (opts.workspace && selection.multi)
        args.push_back("--workspace");
    else if (selection.multi)
        args.insert(args.end(), {"-p", opts.selector});
    // CX target presets and CXC driver triples use different names. For the
    // native preset let the adapter query the driver and bind its exact triple.
    if (!opts.target.empty() && opts.target != host().id)
        args.insert(args.end(), {"--target", opts.target});
    if (untrusted)
        args.push_back("--untrusted");
    auto r = run_process(this_exe(), args, dir);
    auto data = Json::parse(r.out, nullptr, false);
    if (!data.is_object() || !data.contains("exitCode") || data.at("exitCode") != r.status)
        fail("change", "cx formal check returned no valid report");
    return data;
}

// Proof bytes may change. The checked statements, required evidence, bindings,
// policy, toolchain and complete set of instances must remain identical.
string formal_identity(const Json &report, const FormalSelection &selection, bool workspace) {
    auto scope = workspace && selection.multi ? "workspace" : "package";
    if (report.value("format", "") != "cx-formal-check/1" ||
        report.value("command", "") != "formal check" || !report.value("ok", false) ||
        report.at("exitCode") != 0 || report.value("selection", "") != scope ||
        !report.contains("results") || !report.at("results").is_array())
        return {};
    auto digest = [](const Json &value) {
        static const std::regex hex("[0-9a-f]{64}");
        return value.is_string() && std::regex_match(value.get_ref<const string &>(), hex);
    };
    for (auto key : {"toolchainDigest", "policyDigest", "adapterDigest"})
        if (!digest(report.at(key)))
            return {};
    static const Strings levels{"model", "bound", "source", "transform"};
    std::set<string> packages;
    Json rows = Json::object();
    for (auto &item : report.at("results")) {
        auto required = std::find(levels.begin(), levels.end(), item.value("minimum", ""));
        auto achieved = std::find(levels.begin(), levels.end(), item.value("achieved", ""));
        if (item.value("status", "") != "passed" || item.at("diagnostics") != Json::array() ||
            achieved == levels.end() || achieved < required || !digest(item.at("proofDigest")) ||
            !digest(item.at("protectedDigest")) ||
            (achieved != levels.begin() && !digest(item.at("bindingDigest"))))
            return {};
        packages.insert(item.at("package").get<string>());
        auto key = Json::array({item.at("package"), item.at("id"), item.at("instance")}).dump();
        if (rows.contains(key))
            return {};
        rows[key] = Json::array({item.at("statement"), item.at("theorem"), item.at("minimum"),
                                 item.at("bindingDigest"), item.at("protectedDigest")});
    }
    if (packages != selection.packages)
        return {};
    return hash(Json::array({report.at("toolchainDigest"), report.at("policyDigest"),
                             report.at("adapterDigest"), rows}).dump());
}

string formal_reason(const Json &data) {
    if (data.contains("error"))
        return data.at("error").value("message", "formal check failed");
    if (data.value("ok", false))
        return "formal verification does not match the frozen obligations or toolchain";
    return "formal obligations failed. Inspect the formal check report";
}

Json run_snapshot(const Path &dir, const Options &opts) {
    auto args = forward(opts, "test");
    args.emplace_back("--observe");
    args.emplace_back("--json");
    auto r = run_process(this_exe(), args, dir);
    auto data = Json::parse(r.out, nullptr, false);
    if (!data.is_object() || !data.contains("cases"))
        return Json{
            {"status", "not-run"}, {"reason", r.err.substr(0, 8192)}, {"exitCode", r.status}};
    Json result = {{"status", r.status ? "failed" : "passed"},
                   {"exitCode", r.status},
                   {"cases", data.at("cases")},
                   {"passed", data.at("passed")},
                   {"failed", data.at("failed")},
                   {"host", host().id}};
    auto build = load_snapshot(dir, "build");
    if (build.is_object()) {
        result["compiler"] = build.at("compiler");
        result["target"] = build.at("plan").at("target");
    }
    if (opts.semantic) {
        Options clang = opts;
        clang.compiler = "clang";
        clang.locked = false;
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
                auto id = Json::array({call.at("label"), call.at("caller"), call.at("expression")})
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
Json review_snapshot(const Path &dir, const Options &opts, const FormalSelection &selection,
                     const Json &record, bool proof_changed) {
    if (!selection.enabled())
        return run_snapshot(dir, opts);
    auto formal = check_formal(dir, opts, selection, proof_changed);
    auto identity = formal_identity(formal, selection, opts.workspace);
    if (identity.empty() || identity != record.at("formal").at("identity").get<string>())
        return {{"status", "not-run"}, {"exitCode", 1}, {"reason", formal_reason(formal)},
                {"formal", std::move(formal)}};
    auto result = run_snapshot(dir, opts);
    result["formal"] = std::move(formal);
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
        if (old.at("contract") != item.at("contract")) {
            change["status"] = "criterion-changed";
            eligible = false;
            continue;
        }
        change["status"] = item.at("status") == 0 ? "passed" : "failed";
        change["baselineStatus"] = old.at("status") == 0 ? "passed" : "failed";
        change["before"] = old.value("observation", Json(nullptr));
        change["after"] = item.value("observation", Json(nullptr));
        change["outputChanged"] = change.at("before") != change.at("after");
        if (change["before"].contains("peakExtraBytes") &&
            change["after"].contains("peakExtraBytes"))
            change["peakDeltaBytes"] = change["after"]["peakExtraBytes"].get<int64_t>() -
                                       change["before"]["peakExtraBytes"].get<int64_t>();
        if (old.at("contract").contains("budget") &&
            old.at("contract").at("budget").contains("peakIncreaseBytes")) {
            auto cap = old.at("contract").at("budget").at("peakIncreaseBytes");
            change["maximumPeakIncreaseBytes"] = cap;
            if (!change.contains("peakDeltaBytes")) {
                change["status"] = "insufficient";
                eligible = false;
            } else if (change.at("peakDeltaBytes") > cap) {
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
            << candidate.at("protected").size() << "</p>"
            << "<table><thead><tr><th>Scenario</th><th>Baseline</th><th>Candidate</th><th>Result</"
               "th></tr></thead><tbody>";
        for (auto &[id, c] : candidate.at("cases").items())
            out << "<tr><td>" << html_escape(id) << "</td><td>"
                << observation(c.value("before", Json(nullptr))) << "</td><td>"
                << observation(c.value("after", Json(nullptr))) << "</td><td>"
                << html_escape(c.at("status")) << "</td></tr>";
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
    Json result;
    bool proof_changed = false;
};
Json freeze(const Options &o) {
    return {{"package", o.selector}, {"features", o.features},     {"workspace", o.workspace},
            {"filter", o.filter},    {"compiler", o.compiler},     {"cpp", o.cpp},
            {"target", o.target},    {"experiment", o.experiment}, {"runtime", o.runtime},
            {"cuda", o.cuda},        {"cudaArch", o.cuda_arch},    {"cublas", o.cublas},
            {"cudnn", o.cudnn},      {"release", o.release},       {"strict", o.strict},
            {"asan", o.asan},        {"ubsan", o.ubsan},           {"tsan", o.tsan},
            {"timeout", o.timeout},  {"sandbox", o.isolated},      {"locked", o.locked}};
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
                   const FormalSelection &formal,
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
    if (snapshot(root, formal.manifests) != base)
        fail("change", "workspace changed relative to frozen source. Create a new baseline");
    std::vector<std::pair<string, Path>> touched;
    try {
        for (auto &key : chosen.changed) {
            auto dest = local(root, key, "edit path");
            if (dest != root / path(key) || !matches(base, key, dest))
                fail("change", "edit conflict at " + key);
            put(files, key, dest);
            touched.emplace_back(key, dest);
        }
        lock.reset();
        verify();
        if (snapshot(root, formal.manifests) != files)
            fail("change", "workspace changed during verification of the applied result");
    } catch (...) {
        for (auto it = touched.rbegin(); it != touched.rend(); ++it) {
            auto &[key, dest] = *it;
            if (matches(files, key, dest))
                put(base, key, dest);
            else
                cerr << "cx[change] concurrent edit preserved at " << key << "\n";
        }
        throw;
    }
}
} // namespace

string review_revision(const Path &root) { return hash(digests(snapshot(root)).dump()); }
int review_command(const Options &o) {
    if (!std::regex_match(o.baseline, std::regex("[a-zA-Z0-9][a-zA-Z0-9._-]{0,63}")))
        fail("change", "invalid baseline name");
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
        if (opts.selector.empty() && !opts.workspace)
            opts.selector = project.current;
        auto resolved = plans(project, opts);
        auto &plan = resolved.at(0);
        if (!plan.issues.empty())
            fail("change", join(plan.issues, ", "));
        auto cc = compiler_for(plan, opts);
        auto formal = formal_selection(project, opts);
        auto source = snapshot(root, formal.manifests);
        Json record = {{"schema", 1},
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
            if (formal.enabled()) {
                Temp scratch;
                stage(source, scratch.dir);
                write(scratch.dir / "cx.lock", record.at("testLock"));
                stage_packages(frozen.root / ".cx/store", scratch.dir);
                auto report = check_formal(scratch.dir, opts, formal, false);
                auto identity = formal_identity(report, formal, opts.workspace);
                if (identity.empty())
                    fail("change", "cannot freeze formal baseline: " + formal_reason(report));
                record["formal"] = {{"identity", identity},
                                    {"manifests", formal.manifests},
                                    {"proofs", formal.proofs},
                                    {"report", std::move(report)}};
            }
            record["id"] = hash(record.dump());
            if (snapshot(root, formal.manifests) != source)
                fail("change", "workspace changed while freezing source");
            write(tmp / "baseline.json", record.dump(2) + "\n");
            fs::rename(tmp, dir);
        } catch (...) {
            std::error_code ignored;
            fs::remove_all(tmp, ignored);
            throw;
        }
        if (o.json)
            cout << record.dump(2) << "\n";
        else
            cout << "Frozen " << o.baseline << " · " << source.size() << " inputs · "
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
    std::set<string> manifests;
    if (record.contains("formal"))
        manifests = record.at("formal").at("manifests").get<std::set<string>>();
    auto base = snapshot(dir / "source", manifests);
    if (digests(base) != record.at("source"))
        fail("change", "frozen source changed");
    if (o.action == "show") {
        cout << record.dump(2) << "\n";
        return 0;
    }
    auto opts = restore(o, record.at("options"));
    FormalSelection formal;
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
        formal = formal_selection(trusted, opts);
        if (formal.enabled() != record.contains("formal") || formal.manifests != manifests ||
            (formal.enabled() && record.at("formal").at("proofs") != formal.proofs))
            fail("change", "formal review policy differs from baseline");
        auto selection = opts;
        selection.locked = true;
        selection.compiler = record.at("compiler").at("family");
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
            if (formal.proofs.contains(key) && base.contains(key) && incoming.contains(key))
                c.proof_changed = true;
            else if (!implementation(key) || formal.manifests.contains(key)) {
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
    if (o.candidates.size() > 16)
        fail("change", "compare up to 16 source trees in one run");
    for (auto &name : o.candidates)
        add(name, snapshot(fs::canonical(path(name)), manifests));
    if (!o.overlay.empty()) {
        auto patches = Json::parse(read(path(o.overlay)));
        add(o.overlay, apply_overlay(root, base, patches, false));
    }
    if (o.action == "apply" && pool.size() != 1)
        fail("change", "choose exactly one --candidate or --overlay to apply");
    if (pool.empty())
        add("workspace", snapshot(root, manifests));
    opts.locked = true;
    auto cores = job_budget(64, o.jobs);
    auto width = std::min({cores, size_t(3), pool.size() + 1});
    opts.jobs = std::max<int>(1, static_cast<int>(cores / width));
    Json prior;
    parallel_for(pool.size() + 1, static_cast<int>(width), [&](size_t index) {
        Temp scratch;
        auto &inputs = index ? pool[index - 1].files : base;
        auto &output = index ? pool[index - 1].result : prior;
        stage(inputs, scratch.dir);
        if (snapshot(scratch.dir, manifests) != inputs)
            fail("change", "cannot reproduce proposed inputs");
        write(scratch.dir / "cx.lock", record.at("testLock"));
        stage_dependencies(scratch.dir);
        output = review_snapshot(scratch.dir, opts, formal, record,
                                 index && pool[index - 1].proof_changed);
    });
    Json report = {{"schema", 1},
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
        bool eligible = result.at("status") == "passed" && prior.contains("cases") &&
                        !prior.at("cases").empty();
        auto cases = compare_cases(prior, result, eligible);
        Strings reasons;
        if (!c.protected_edits.empty()) {
            eligible = false;
            reasons.push_back("Excluded changes to frozen inputs: " +
                              join(c.protected_edits, ", "));
        }
        if (!prior.contains("cases"))
            reasons.push_back("Baseline could not run: " + prior.value("reason", ""));
        if (result.at("status") != "passed")
            reasons.push_back(result.value("reason", "At least one case failed"));
        Json row = {{"name", c.name},       {"sourceId", hash(digests(c.files).dump())},
                    {"changed", c.changed}, {"protected", c.protected_edits},
                    {"cases", cases},       {"exitCode", result.at("exitCode")}};
        if (result.contains("formal"))
            row["formal"] = result.at("formal");
        if (opts.semantic) {
            if (prior.contains("calls") && result.contains("calls"))
                row["callChanges"] = Json::diff(prior.at("calls"), result.at("calls"));
            else {
                eligible = false;
                reasons.push_back(
                    "Missing requested semantic evidence: " +
                    result.value("semanticReason", prior.value("semanticReason", "")));
            }
        }
        row["status"] = eligible                                                  ? "eligible"
                        : (!prior.contains("cases") || !result.contains("cases")) ? "not-run"
                                                                                  : "rejected";
        row["reason"] = join(reasons, "\n");
        all = all && eligible;
        report["candidates"].push_back(std::move(row));
    }
    if (!o.out.empty())
        review_page(report, o.out);
    if (o.action == "apply" && all) {
        auto &edited = pool.at(0);
        auto locked = record.at("testLock").get<string>();
        if (!base.contains("cx.lock") || base.at("cx.lock") != locked) {
            edited.files["cx.lock"] = locked;
            edited.changed.push_back("cx.lock");
            report["lockUpdated"] = true;
        }
        stage_dependencies(root);
        try {
            apply_changes(root, base, edited, formal, [&] {
                auto verify = opts;
                verify.semantic = false;
                verify.force = true;
                auto checked = review_snapshot(root, verify, formal, record, edited.proof_changed);
                bool ok = checked.at("status") == "passed";
                report["appliedEvidence"] = checked;
                report["appliedCases"] = compare_cases(prior, checked, ok);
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
    write(dir / ("review-" + nonce() + ".json"), report.dump(2) + "\n");
    if (o.json)
        cout << report.dump(2) << "\n";
    else {
        for (auto &item : report.at("candidates")) {
            cout << item.at("status").get<string>() << "  " << item.at("name").get<string>() << "  "
                 << item.at("changed").size() << " edits, " << item.at("cases").size()
                 << " cases\n";
            if (item.at("reason") != "")
                cerr << item.at("reason").get<string>() << "\n";
        }
        if (report.at("applied").get<bool>())
            cout << "Applied to " << u8(root) << "\n";
    }
    return all ? 0 : 1;
}
} // namespace cx
