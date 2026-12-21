#include "cx.hpp"
#include "diagnostic.hpp"
#include "safety.hpp"
#include "parallel.hpp"
#include "service.hpp"
#include <algorithm>
#ifndef _WIN32
#include <unistd.h>
#endif

namespace cx {
namespace {
Strings frontend_flags(const Json &unit) {
    auto args = unit.at("arguments").get<Strings>();
    if (args.size() < 5 || args.at(args.size() - 4) != "-c")
        fail("inspect", "unexpected compiler command");
    args.erase(args.end() - 4, args.end());
    args.erase(args.begin());
    std::erase_if(args, [](const string &a) { return a.starts_with("-fmodule-output="); });
    return args;
}
bool matches(const Json &obj, const string &query) {
    return obj.value("usr", "") == query || obj.value("name", "") == query ||
           obj.value("qualified", "") == query;
}
Json graph_query(const Plan &plan, const Json &summary, const Options &o) {
    std::set<string> modules{o.arg}, packages, labels;
    Json result = Json::array();
    if (plan.nodes.contains(o.arg))
        packages.insert(o.arg);
    for (const auto &u : summary.at("units")) {
        if (u["module"] == o.arg || u["label"] == o.arg || u["source"] == o.arg) {
            if (!u.at("module").get<string>().empty())
                modules.insert(u.at("module").get<string>());
            packages.insert(u.at("package").get<string>());
        }
    }
    bool changed = true;
    while (changed) {
        changed = false;
        for (const auto &u : summary.at("units")) {
            auto imports = u.at("imports").get<Strings>();
            if (!std::any_of(imports.begin(), imports.end(),
                             [&](const string &m) { return modules.contains(m); }))
                continue;
            string label = u.at("label");
            if (!labels.insert(label).second)
                continue;
            if (o.query == "importers")
                result.push_back(
                    {{"package", u.at("package")}, {"label", label}, {"imports", imports}});
            else {
                packages.insert(u.at("package").get<string>());
                if (!u.at("module").get<string>().empty())
                    modules.insert(u.at("module").get<string>());
                changed = true;
            }
        }
    }
    if (o.query == "affected") {
        for (auto &id : plan.order) {
            const auto &pkg = plan.nodes.at(id);
            auto affected = [&](const string &dep) { return packages.contains(dep); };
            if (std::any_of(pkg.deps.begin(), pkg.deps.end(), affected) ||
                std::any_of(pkg.tools.begin(), pkg.tools.end(), affected))
                packages.insert(id);
            if (!packages.contains(id))
                continue;
            Json scenarios = Json::array();
            if (pkg.cfg.contains("scenarios"))
                for (auto &[name, _] : pkg.cfg.at("scenarios").items())
                    scenarios.push_back(name);
            result.push_back({{"package", id},
                              {"scenarios", scenarios},
                              {"role", pkg.is_host ? "host" : "target"}});
        }
    }
    return result;
}
Json collect(const Plan &plan, const Compiler &cc, const Options &opts, const Json &summary) {
    if (!cc.clang)
        fail("inspect", "semantic queries require --compiler clang with a compatible worker");
    auto worker = binary(this_exe().parent_path() / "cx-clang-worker");
    if (!fs::is_regular_file(worker))
        fail("inspect", "cx-clang-worker is missing next to cx");
    auto resources =
        trim(invoke(cc.exe, {"-print-resource-dir"}, plan.root, "Clang resource directory"));
    std::vector<Json> units;
    std::set<string> seen;
    for (const auto &u : summary.at("units")) {
        string id = u.at("package");
        if (id == "@std" || plan.nodes.at(id).is_host ||
            (u.at("test") != "" && opts.command != "call"))
            continue;
        if (seen.insert(u.at("source")).second)
            units.push_back(u);
    }
    std::vector<Json> facts(units.size());
    auto worker_id = file_hash(worker);
    std::atomic<size_t> reused = 0;
    parallel_for(units.size(), opts.jobs, [&](size_t i) {
        auto &unit = units.at(i);
        auto args = frontend_flags(unit);
        string source = unit.value("generatedSource", unit.at("source").get<string>());
        auto digest = file_hash(path(source));
        args.insert(args.begin(), {u8(cc.exe), source, "-resource-dir=" + resources});
        auto key =
            "facts/" +
            hash(Json::array({1, worker_id, cc.data(), unit.at("key"), digest, args}).dump());
        if (!opts.force && opts.command != "call") {
            auto stored = load_snapshot(plan.root, key);
            if (stored.is_object() && stored.contains("value") &&
                stored.value("checksum", "") == hash(key + stored.at("value").dump())) {
                facts.at(i) = std::move(stored.at("value"));
                ++reused;
                return;
            }
        }
        auto output = invoke(worker, args, path(unit.at("directory")),
                             "Clang AST " + unit.at("label").get<string>());
        if (digest != file_hash(path(source)))
            fail("stale", "source changed during inspection: " + source);
        auto result = Json::parse(output);
        if (result.at("clang") != cc.version)
            fail("inspect", "worker and frontend Clang versions differ");
        result["sha256"] = digest;
        if (opts.command != "call")
            save_snapshot(plan.root, key,
                          {{"checksum", hash(key + result.dump())}, {"value", result}});
        facts.at(i) = std::move(result);
    });
    Json report = {{"schema", 1},
                   {"compiler", cc.data()},
                   {"target", plan.target.id},
                   {"roots", plan.roots},
                   {"symbols", Json::array()},
                   {"calls", Json::array()},
                   {"references", Json::array()},
                   {"files", Json::object()},
                   {"scope", "explicit main-file declarations and direct call facts"}};
    for (size_t i = 0; i < units.size(); ++i) {
        auto &unit = units[i];
        report["files"][unit.at("source").get<string>()] =
            unit.contains("generatedSource") ? unit.at("sourceSha256") : facts[i].at("sha256");
        for (auto field : {"symbols", "calls", "references"}) {
            for (auto &row : facts[i].at(field)) {
                for (auto key : {"package", "module", "label", "source"})
                    row[key] = unit.at(key);
                report[field].push_back(std::move(row));
            }
        }
    }
    report["index"] = {{"reused", reused.load()}, {"analyzed", units.size() - reused.load()}};
    for (auto &[file, digest] : report.at("files").items())
        if (file_hash(path(file)) != digest.get<string>())
            fail("stale", "source changed during inspection: " + file);
    if (opts.command != "call")
        save_snapshot(plan.root, "latest/semantic", report);
    return report;
}
Json changes(const Json &old, const Json &now) {
    for (const auto &key : {"compiler", "target", "roots"})
        if (old.at(key) != now.at(key))
            fail("diff", string(key) + " changed. Capture a comparable baseline.");
    Json result = Json::array();
    auto compare = [&](const string &category, auto key, auto value) {
        auto index = [&](const Json &input) {
            std::map<string, Json> values;
            for (auto &row : input.at(category)) {
                auto name = key(row).dump();
                values[name].push_back(value(row));
            }
            return values;
        };
        auto before = index(old), after = index(now);
        std::set<string> all;
        for (auto &[k, _] : before)
            all.insert(k);
        for (auto &[k, _] : after)
            all.insert(k);
        for (auto &k : all) {
            const auto &a = before[k];
            const auto &b = after[k];
            if (a == b)
                continue;
            result.push_back({{"kind", category},
                              {"anchor", Json::parse(k)},
                              {"before", a},
                              {"after", b},
                              {"status", a.is_null()                      ? "added"
                                         : b.is_null()                    ? "removed"
                                         : a.size() != 1 || b.size() != 1 ? "ambiguous-group"
                                                                          : "changed"}});
        }
    };
    compare(
        "calls",
        [](auto &r) { return Json::array({r.at("label"), r.at("caller"), r.at("expression")}); },
        [](auto &r) {
            return Json{{"callee", r.at("qualified")},
                        {"usr", r.at("usr")},
                        {"signature", r.at("signature")},
                        {"result", r.at("result")},
                        {"direct", r.at("direct")},
                        {"conversions", r.value("argumentConversions", Json::array())},
                        {"adl", r.value("adl", false)},
                        {"templateArguments", r.value("templateArguments", Json::array())}};
        });
    compare(
        "symbols",
        [](auto &r) { return Json::array({r.at("label"), r.at("qualified"), r.at("kind")}); },
        [](auto &r) {
            return Json{{"usr", r.at("usr")},
                        {"type", r.at("type")},
                        {"exported", r.at("exported")},
                        {"layout", r.value("layout", Json(nullptr))},
                        {"constant", r.value("constant", Json(nullptr))},
                        {"constraint", r.value("constraint", Json(nullptr))},
                        {"attributes", r.value("attributes", Json::array())}};
        });
    return result;
}
void render(const Options &opts, const Json &result) {
    if (opts.json) {
        cout << result.dump(2) << "\n";
        return;
    }
    for (const auto &r : result) {
        if (!r.contains("qualified")) {
            cout << r.dump() << "\n";
            continue;
        }
        cout << r.at("label").get<string>() << ":" << r.at("line") << ":" << r.at("column") << "  "
             << r.value("kind", r.value("caller", "")) << "  " << r.at("qualified").get<string>()
             << "  " << r.value("type", r.value("signature", "")) << "\n";
    }
    if (result.empty())
        cerr << "No results in this selection.\n";
}
} // namespace
void record_build(const Path &root, const Options &opt, const Json &summary) {
    if (opt.checked_examples)
        return;
    save_snapshot(root, "build", summary);
    if (!opt.save.empty() && (opt.command == "build" || opt.command == "graph"))
        save_snapshot(root, "graph/" + opt.save, summary);
}
namespace {
int compare_build(const Plan &plan, const Options &opt, const Json &summary) {
    auto old = load_snapshot(plan.root, "graph/" + opt.baseline);
    if (!old.is_object())
        fail("diff", "capture the baseline with cx build --save " + opt.baseline);
    auto index = [](const Json &data) {
        Json units = Json::object();
        for (auto &u : data.at("units")) {
            auto key = u.at("group").get<string>() + "/" + u.at("label").get<string>();
            units[key] = {{"package", u.at("package")},
                          {"key", u.at("key")},
                          {"module", u.at("module")},
                          {"imports", u.at("imports")},
                          {"arguments", u.at("arguments")}};
        }
        return units;
    };
    auto before = index(old), now = index(summary);
    Json entries = Json::array();
    for (auto &[k, v] : before.items()) {
        if (!now.contains(k)) {
            entries.push_back({{"id", k}, {"status", "removed"}, {"before", v.at("key")}});
            continue;
        }
        auto &n = now.at(k);
        if (v == n)
            continue;
        Json fields = Json::object();
        for (auto field : {"package", "module", "imports", "arguments", "key"})
            if (v.at(field) != n.at(field))
                fields[field] = {{"before", v.at(field)}, {"after", n.at(field)}};
        entries.push_back({{"id", k}, {"status", "changed"}, {"fields", fields}});
    }
    for (auto &[k, v] : now.items())
        if (!before.contains(k))
            entries.push_back({{"id", k}, {"status", "added"}, {"after", v.at("key")}});
    Json changes = {{"schema", 1},
                    {"baseline", opt.baseline},
                    {"units", entries},
                    {"compiler", Json::diff(old.at("compiler"), summary.at("compiler"))},
                    {"plan", Json::diff(old.at("plan"), summary.at("plan"))},
                    {"scope", "selected build inputs and resolved options"}};
    if (opt.json)
        cout << changes.dump(2) << "\n";
    else {
        for (auto &entry : entries)
            cout << entry.at("status").get<string>() << "  " << entry.at("id").get<string>()
                 << "\n";
        cout << entries.size() << " translation units changed, " << changes.at("compiler").size()
             << " compiler changes, " << changes.at("plan").size() << " plan changes\n";
    }
    return 0;
}
} // namespace
Json query_index(const Json &report, const string &kind, const string &name, size_t limit) {
    static const std::set<string> kinds = {"symbol",    "references",  "implementations", "calls",
                                           "callers",   "callees",     "overloads",       "layout",
                                           "constants", "constraints", "annotations"};
    if (!kinds.contains(kind) || name.empty())
        fail("params", "unknown query kind or empty symbol");
    bool calls = kind == "calls" || kind == "callers" || kind == "callees" || kind == "overloads";
    const char *field = kind == "references" ? "references" : calls ? "calls" : "symbols";
    Json result = Json::array();
    std::map<string, Json> declarations;
    if (kind == "overloads") {
        for (const auto &row : report.at("symbols")) {
            auto category = row.at("kind").get<string>();
            if (category != "Function" && category != "FunctionTemplate" && category != "CXXMethod")
                continue;
            if (!matches(row, name) && row.value("qualified", "") != name &&
                row.value("name", "") != name && !name.starts_with("c:"))
                continue;
            Json entry = Json::object();
            for (const auto &key : {"usr", "label", "line", "column", "signature", "type", "module",
                                    "constraint", "exported"})
                if (row.contains(key))
                    entry[key] = row.at(key);
            declarations[row.at("qualified").get<string>()].push_back(std::move(entry));
        }
    }
    std::map<string, size_t> callers;
    for (const auto &entry : report.at(field)) {
        bool keep = matches(entry, name);
        if (kind == "implementations") {
            keep = keep && entry.value("definition", false);
            for (auto &base : entry.value("overrides", Json::array()))
                if (matches(base, name))
                    keep = true;
        }
        if (kind == "layout")
            keep = keep && (entry.contains("layout") || entry.contains("layoutUnavailable"));
        if (kind == "constants")
            keep = keep && entry.contains("constant");
        if (kind == "constraints")
            keep = keep && entry.contains("constraint");
        if (kind == "annotations")
            keep = keep && entry.contains("attributes");
        if (kind == "callees")
            keep = entry.value("caller", "") == name || entry.value("callerUsr", "") == name;
        if (!keep)
            continue;
        if (kind == "callers") {
            if (entry.value("caller", "").empty())
                continue;
            auto key =
                Json::array({entry.at("label"), entry.at("caller"), entry.value("callerUsr", "")})
                    .dump();
            if (!callers.contains(key)) {
                if (limit && result.size() >= limit)
                    break;
                callers[key] = result.size();
                result.push_back({{"qualified", entry.at("caller")},
                                  {"usr", entry.value("callerUsr", "")},
                                  {"kind", "caller"},
                                  {"label", entry.at("label")},
                                  {"line", entry.at("line")},
                                  {"column", entry.at("column")},
                                  {"sites", Json::array()}});
            }
            result[callers.at(key)]["sites"].push_back({{"line", entry.at("line")},
                                                        {"column", entry.at("column")},
                                                        {"callee", entry.at("usr")},
                                                        {"expression", entry.at("expression")}});
            continue;
        }
        if (limit && result.size() >= limit)
            break;
        result.push_back(entry);
        if (kind == "overloads") {
            auto &call = result.back();
            string q = call.at("qualified");
            call["indexedDeclarations"] =
                declarations.contains(q) ? declarations.at(q) : Json::array();
            call["lookupScope"] = "same qualified name in indexed source files; visibility, ADL "
                                  "and rejected candidates are not reconstructed";
            call["candidateSetComplete"] = false;
        }
    }
    return result;
}
Json semantic_facts(const Plan &p, const Compiler &cc, const Options &o, const Json &summary) {
    return collect(p, cc, o, summary);
}
int trace_compile(const Plan &, const Compiler &, const Options &, const Json &);
bool clang_index(const Options &o) {
    return o.command == "lsp" || o.command == "inspect" || o.command == "doc" ||
           (o.command == "diff" && o.semantic) ||
           (o.command == "query" && o.query != "importers" && o.query != "affected");
}
int analyze(const Plan &plan, const Compiler &cc, const Options &o, const Json &summary) {
    if (o.verifier && cc.family == "cxc" && clang_index(o)) {
        // CXC has already checked every production TU, and ran any requested
        // documentation tests. Clang must build its own module index. Never
        // use its products to run tests or replace the verified build record.
        Options index = o;
        index.verifier.reset();
        index.checked_examples = std::make_shared<Json>(summary.value("examples", Json::object()));
        index.compiler = "clang";
        index.doc_test = false;
        index.asan = index.ubsan = index.tsan = false;
        Compiler reader("clang", plan.root, plan.target.id);
        return execute(plan, reader, index);
    }
    if (o.command == "trace")
        return trace_compile(plan, cc, o, summary);
    if (o.command == "diff" && !o.semantic)
        return compare_build(plan, o, summary);
    if (o.command == "graph") {
        if (o.json)
            cout << summary.dump(2) << "\n";
        else
            for (const auto &u : summary.at("units"))
                cout << "  " << u.at("level") << "   " << u.at("label").get<string>() << "  "
                     << u.at("module").get<string>() << "  ←  "
                     << join(u.at("imports").get<Strings>(), ", ") << "\n";
        return 0;
    }
    if (o.command == "lsp") {
        auto exe = u8(tool("clangd"));
        auto db = "--compile-commands-dir=" + u8(plan.root / ".cx");
#ifdef _WIN32
        return run_process(path(exe), {db, "--background-index"}, fs::current_path(), false).status;
#else
        ::execl(exe.c_str(), exe.c_str(), db.c_str(), "--background-index",
                static_cast<char *>(nullptr));
        fail("lsp", "could not launch clangd");
#endif
    }
    if (o.command == "expand") {
        auto file = fs::canonical(path(o.source));
        for (auto &unit : summary.at("units"))
            if (path(unit.at("source")) == file) {
                auto args = frontend_flags(unit);
                args.insert(args.end(), {"-E", "-P", unit.value("generatedSource", u8(file))});
                auto data =
                    invoke(cc.exe, args, path(unit.at("directory")), "preprocessing " + o.source);
                if (o.json)
                    cout << Json{{"source", u8(file)}, {"expanded", data}}.dump(2) << "\n";
                else
                    cout << data;
                return 0;
            }
        fail("expand", "the file is outside the selected translation units");
    }
    if (o.command == "query" && (o.query == "importers" || o.query == "affected")) {
        render(o, graph_query(plan, summary, o));
        return 0;
    }
    auto report = collect(plan, cc, o, summary);
    if (o.command == "doc") {
        report["examples"] =
            o.checked_examples ? *o.checked_examples : summary.value("examples", Json::object());
        return documentation(plan, o, report);
    }
    if (o.command == "inspect") {
        if (!o.save.empty())
            save_snapshot(plan.root, "semantic/" + o.save, report);
        render(o, o.json ? report : report.at("symbols"));
        return 0;
    }
    if (o.command == "diff") {
        auto before = load_snapshot(plan.root, "semantic/" + o.baseline);
        if (!before.is_object())
            fail("diff", "capture the baseline with cx inspect --save " + o.baseline);
        render(o, changes(before, report));
        return 0;
    }
    auto result = query_index(report, o.query, o.arg);
    if (!o.json && (o.query == "layout" || o.query == "overloads" || o.query == "constants" ||
                    o.query == "constraints" || o.query == "annotations" || o.query == "callers" ||
                    o.query == "callees"))
        cout << result.dump(2) << "\n";
    else
        render(o, result);
    return 0;
}
int explain_diagnostic(const Options &o) {
    const std::map<string, string> known = {
        {"-Wreturn-local-addr", "The return value refers to an automatic local. Return an owning "
                                "value or use storage that outlives the call."},
        {"-Wreturn-stack-address",
         "The address or reference points into a stack frame that is about to end."},
        {"-Wdangling",
         "A non-owning object may outlive the storage it refers to. Check the owner's lifetime."},
        {"-Wconversion",
         "An implicit conversion may change the value. Check the range before narrowing."},
        {"-Wshadow",
         "A nearer declaration hides another name. Rename it or qualify the intended declaration."},
        {"-Wunused-variable", "The declared value is never used. Remove it or use it explicitly."},
        {"-Wunsafe-buffer-usage",
         "The compiler cannot establish the bounds of this access. Carry a span or checked range."},
        {"bugprone-dangling-handle",
         "A view or iterator may refer to an expired temporary. Keep its owner alive."},
        {"permission", "Inspect the build dependency and its inputs with cx plan. Only enable "
                       "--allow-tools for reviewed code."},
        {"module",
         "Inspect providers, exported module names and imports with cx graph and cx plan."},
        {"lock", "Resolve the selected package and toolchain using cx lock, then review cx.lock."}};
    if (auto item = diagnostic_help(o.arg); item.is_object()) {
        item["format"] = "cx-diagnostic-explanation/1";
        if (o.json)
            cout << item.dump(2) << "\n";
        else
            cout << o.arg << "  " << item.at("title").get<string>() << "\n\n"
                 << item.at("explanation").get<string>() << "\n"
                 << item.at("suggestions").front().get<string>() << "\n";
        return 0;
    }
    if (o.arg.starts_with("CX") && o.arg.size() == 6 && o.arg[2] >= '1' && o.arg[2] <= '3')
        return explain_safety(o);
    auto key = o.arg;
    if (key.starts_with("W"))
        key = "-" + key;
    if (key.starts_with("-Werror="))
        key = "-W" + key.substr(8);
    auto it = known.find(key);
    if (it == known.end())
        fail("explain", "no local explanation for " + key + ". Inspect cx diagnostics --json.");
    if (o.json)
        cout << Json{{"code", key}, {"explanation", it->second}}.dump(2) << "\n";
    else
        cout << key << "  " << it->second << "\n";
    return 0;
}
} // namespace cx
