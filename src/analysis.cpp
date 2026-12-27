#include "cx.hpp"
#include <iostream>
#include "resolutions.hpp"
#include "diagnostic.hpp"
#include "safety.hpp"
#include "parallel.hpp"
#include "service.hpp"
#include "evidence_scope.hpp"
#include "cppfront.hpp"
#include "inputs.hpp"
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
Json collect(const Plan &plan, const Compiler &cc, const Options &opts, const Json &summary) {
    if (!cc.clang)
        fail("inspect", "semantic queries require --compiler clang with a compatible worker");
    if (!opts.semantic_inputs)
        fail("evidence", "semantic queries require this build's explicit input observations");
    opts.semantic_inputs->validate();
    auto worker = binary(this_exe().parent_path() / "cx-clang-worker");
    if (!fs::is_regular_file(worker))
        fail("inspect", "cx-clang-worker is missing next to cx");
    auto resources =
        trim(invoke(cc.exe, {"-print-resource-dir"}, plan.root, "Clang resource directory"));
    opts.semantic_inputs->validate();
    if (opts.cpp2_index_replay)
        opts.cpp2_index_replay->validate();
    std::vector<Json> units;
    std::map<string, Json> seen;
    for (const auto &u : summary.at("units")) {
        string id = u.at("package");
        if (id == "@std" || plan.nodes.at(id).is_host ||
            (u.at("test") != "" && opts.command != "call"))
            continue;
        // One source can be compiled by several packages or module groups with
        // different definitions. Keep the context stable across input changes;
        // the action key is evidence, not the identity used by semantic diffs.
        auto identity = Json::array({u.at("group"), u.at("package"), u.at("label"),
                                     u.at("module"), u.at("test")});
        auto context = hash(identity.dump());
        auto action = Json::array({u.at("source"), u.at("key"), u.at("arguments")});
        if (auto found = seen.find(context); found != seen.end()) {
            if (found->second != action)
                fail("inspect", "multiple compiler actions have the same semantic context");
        } else {
            seen.emplace(context, std::move(action));
            units.push_back(u);
            units.back()["context"] = context;
        }
    }
    std::vector<Json> facts(units.size());
    std::vector<string> pending_facts(units.size());
    auto worker_id = file_hash(worker);
    std::atomic<size_t> reused = 0;
    parallel_for(units.size(), opts.jobs, [&](size_t i) {
        auto &unit = units.at(i);
        auto args = frontend_flags(unit);
        string source = unit.value("generatedSource", unit.at("source").get<string>());
        auto digest = file_hash(path(source));
        auto logical_digest = unit.contains("generatedSource")
                                  ? file_hash(path(unit.at("source")))
                                  : digest;
        const auto &expected = unit.contains("generatedSource") ? unit.at("generatedSha256")
                                                              : unit.at("sourceSha256");
        if (logical_digest != unit.at("sourceSha256").get_ref<const string &>() ||
            digest != expected.get_ref<const string &>())
            fail("stale", "source changed after the recorded build: " +
                              unit.at("source").get<string>());
        args.insert(args.begin(), {u8(cc.exe), source, "-resource-dir=" + resources});
        auto identity = Json::array({2, worker_id, cc.data(), unit.at("key"), digest, args,
                                    opts.semantic_inputs->identity()});
        if (opts.cpp2_index_replay)
            identity.push_back(opts.cpp2_index_replay->identity());
        auto key = "facts/" + hash(identity.dump());
        if (!opts.force && opts.command != "call" && opts.semantic_inputs->cacheable()) {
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
        if (opts.command != "call" && opts.semantic_inputs->cacheable())
            pending_facts[i] = key;
        facts.at(i) = std::move(result);
    });
    Json report = {{"schema", 1},
                   {"inputSchema", 2},
                   {"contextSchema", 1},
                   {"contexts", Json::object()},
                   {"compiler", cc.data()},
                   {"target", plan.target.id},
                   {"roots", plan.roots},
                   {"symbols", Json::array()},
                   {"calls", Json::array()},
                   {"references", Json::array()},
                   {"files", Json::object()},
                   {"scope", "explicit main-file declarations and direct call facts"}};
    report["inputValidation"] = opts.semantic_inputs->provenance();
    if (opts.cpp2_index_replay)
        report["sourceVerification"] = opts.cpp2_index_replay->provenance();
    for (size_t i = 0; i < units.size(); ++i) {
        auto &unit = units[i];
        Json context = Json::object();
        for (auto key : {"group", "package", "label", "source", "module", "test"})
            context[key] = unit.at(key);
        context["unitKey"] = unit.at("key");
        report["contexts"][unit.at("context").get<string>()] = std::move(context);
        auto source = unit.at("source").get<string>();
        auto digest = unit.contains("generatedSource") ? unit.at("sourceSha256")
                                                     : facts[i].at("sha256");
        const auto &expected = unit.contains("generatedSource") ? unit.at("generatedSha256")
                                                              : unit.at("sourceSha256");
        if (facts[i].at("sha256") != expected || digest != unit.at("sourceSha256") ||
            (report["files"].contains(source) && report["files"].at(source) != digest))
            fail("stale", "compilation contexts observed different source contents: " + source);
        report["files"][source] = std::move(digest);
    }
    report["index"] = {{"reused", reused.load()}, {"analyzed", units.size() - reused.load()}};
    for (auto &[file, digest] : report.at("files").items())
        if (file_hash(path(file)) != digest.get<string>())
            fail("stale", "source changed during inspection: " + file);
    if (opts.cpp2_index_replay)
        opts.cpp2_index_replay->validate();
    opts.semantic_inputs->validate();
    // No input-dependent checks follow publication of these raw worker facts.
    // A rejected replay must not leave facts under the accepted action's key.
    for (size_t i = 0; i < pending_facts.size(); ++i)
        if (!pending_facts[i].empty())
            save_snapshot(plan.root, pending_facts[i],
                          {{"checksum", hash(pending_facts[i] + facts[i].dump())},
                           {"value", facts[i]}});
    for (size_t i = 0; i < units.size(); ++i)
        for (auto field : {"symbols", "calls", "references"})
            for (auto &row : facts[i].at(field)) {
                for (auto key : {"package", "group", "module", "label", "source", "context"})
                    row[key] = units[i].at(key);
                if (opts.cpp2_index_replay && units[i].contains("generatedSource"))
                    opts.cpp2_index_replay->map_location(units[i], row);
                report[field].push_back(std::move(row));
            }
    if (opts.command != "call")
        derived_evidence(plan.root, "latest/semantic", report, "",
                         opts.semantic_inputs->workspace_inputs());
    return report;
}
Json changes(const Json &old, const Json &now) {
    if (old.value("contextSchema", 0) != 1)
        fail("diff", "the semantic baseline predates compilation contexts. Recapture it with cx inspect --save.");
    if (old.value("inputSchema", 0) != 2)
        fail("diff", "the semantic baseline predates producer-bound inputs. Recapture it with cx inspect --save.");
    if (!old.contains("inputValidation") || !old.at("inputValidation").is_object() ||
        old.at("inputValidation").value("factsProtocol", 0) != 2)
        fail("diff", "the semantic baseline predates validated header inputs. Recapture it with cx inspect --save.");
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
        [](auto &r) {
            return Json::array({r.at("label"), r.at("caller"), r.at("expression"),
                                r.at("context"), r.value("callerUsr", "")});
        },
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
        [](auto &r) {
            return Json::array({r.at("label"), r.at("qualified"), r.at("kind"), r.at("context")});
        },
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
        std::cout << result.dump(2) << "\n";
        return;
    }
    for (const auto &r : result) {
        if (!r.contains("qualified")) {
            std::cout << r.dump() << "\n";
            continue;
        }
        std::cout << r.at("label").get<string>() << ":" << r.at("line").dump() << ":" << r.at("column").dump() << "  "
             << r.value("kind", r.value("caller", "")) << "  " << r.at("qualified").get<string>()
             << "  " << r.value("type", r.value("signature", "")) << "\n";
    }
    if (result.empty())
        std::cerr << "No results in this selection.\n";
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
        std::cout << changes.dump(2) << "\n";
    else {
        for (auto &entry : entries)
            std::cout << entry.at("status").get<string>() << "  " << entry.at("id").get<string>()
                 << "\n";
        std::cout << entries.size() << " translation units changed, " << changes.at("compiler").size()
             << " compiler changes, " << changes.at("plan").size() << " plan changes\n";
    }
    return 0;
}
} // namespace
Json query_index(const Json &report, const string &kind, const string &name, size_t limit) {
    if (report.value("contextSchema", 0) != 1)
        fail("inspect", "the recorded semantic index predates compilation contexts. Refresh it with cx inspect.");
    if (report.value("inputSchema", 0) != 2)
        fail("inspect", "the recorded semantic index predates producer-bound inputs. Refresh it with cx inspect.");
    if (!report.contains("inputValidation") || !report.at("inputValidation").is_object() ||
        report.at("inputValidation").value("factsProtocol", 0) != 2)
        fail("inspect", "the recorded semantic index predates validated header inputs. Refresh it with cx inspect.");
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
            for (const auto &key : {"usr", "context", "group", "package", "label", "line", "column", "signature", "type", "module",
                                    "constraint", "exported"})
                if (row.contains(key))
                    entry[key] = row.at(key);
            auto key = Json::array({row.at("context"), row.at("qualified")}).dump();
            declarations[key].push_back(std::move(entry));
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
                Json::array({entry.at("context"), entry.at("label"), entry.at("caller"), entry.value("callerUsr", "")})
                    .dump();
            if (!callers.contains(key)) {
                if (limit && result.size() >= limit)
                    break;
                callers[key] = result.size();
                result.push_back({{"qualified", entry.at("caller")},
                                  {"usr", entry.value("callerUsr", "")},
                                  {"kind", "caller"},
                                  {"context", entry.at("context")},
                                  {"group", entry.at("group")},
                                  {"package", entry.at("package")},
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
            auto q = Json::array({call.at("context"), call.at("qualified")}).dump();
            call["indexedDeclarations"] =
                declarations.contains(q) ? declarations.at(q) : Json::array();
            call["lookupScope"] = "same qualified name in the indexed compilation context; visibility, ADL "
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
           (o.command == "query" && o.query != "importers" && o.query != "affected" &&
            !wants_resolutions(o));
}
int analyze(const Plan &plan, const Compiler &cc, const Options &o, const Json &summary) {
    if (o.verifier && cc.family == "cxc" && clang_index(o)) {
        if (!o.cpp2_index_replay &&
            std::any_of(summary.at("units").begin(), summary.at("units").end(),
                        [](const Json &unit) { return unit.contains("generatedSource"); }))
            fail("cppfront", "verified Cpp2 index replay currently supports native targets only");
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
            std::cout << summary.dump(2) << "\n";
        else
            for (const auto &u : summary.at("units"))
                std::cout << "  " << u.at("level").dump() << "   " << u.at("label").get<string>() << "  "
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
                    std::cout << Json{{"source", u8(file)}, {"expanded", data}}.dump(2) << "\n";
                else
                    std::cout << data;
                return 0;
            }
        fail("expand", "the file is outside the selected translation units");
    }
    if (o.command == "query" && (o.query == "importers" || o.query == "affected")) {
        render(o, graph_rows(plan.root, summary, o.query, o.arg));
        return 0;
    }
    if (wants_resolutions(o))
        return query_resolutions(plan, cc, o, summary);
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
        std::cout << result.dump(2) << "\n";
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
            std::cout << item.dump(2) << "\n";
        else
            std::cout << o.arg << "  " << item.at("title").get<string>() << "\n\n"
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
        std::cout << Json{{"code", key}, {"explanation", it->second}}.dump(2) << "\n";
    else
        std::cout << key << "  " << it->second << "\n";
    return 0;
}
} // namespace cx
