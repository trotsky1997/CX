#include "service.hpp"
#include <iostream>
#include "resolutions.hpp"
#include "evidence_scope.hpp"
#include "scenario.hpp"
#include "snapshot.hpp"
#include "cxdap.hpp"
#include <algorithm>
#ifndef _WIN32
#include <unistd.h>
#endif

namespace cx {
namespace {
Path service_root() {
    // Project discovery is read-only and respects explicit workspace exclusions.
    return Project(fs::current_path()).root;
}
Json descriptions() {
    Json tools = Json::array();
    auto add = [&](const string &name, const string &info, Json fields = Json::object(),
                   Strings required = {}) {
        tools.push_back(
            {{"name", "cx_" + name},
             {"description", info},
             {"inputSchema",
              {{"type", "object"},
               {"properties", fields},
               {"required", required},
               {"additionalProperties", false}}},
             {"annotations",
              {{"readOnlyHint", true}, {"destructiveHint", false}, {"openWorldHint", false}}}});
    };
    add("metadata",
        "Get the last compiled package selection, compiler and target from local CX evidence.");
    add("graph", "Read module and source relationships from the last build.");
    add("query",
        "Read recorded imports, package impact, CXC overload decisions or the Clang semantic "
        "index.",
        {{"kind",
          {{"type", "string"},
           {"enum", Strings{"symbol", "references", "implementations", "calls", "callers",
                            "callees", "overloads", "layout", "constants", "constraints",
                            "annotations", "importers", "affected", "resolutions"}}}},
         {"name", {{"type", "string"}, {"minLength", 1}}},
         {"limit", {{"type", "integer"}, {"minimum", 1}, {"maximum", 1000}}}},
        {"kind", "name"});
    add("diagnostics", "Read recorded diagnostics. Does not compile or run a project.");
    add("tests", "Read test status without disclosing scenario arguments, observations or standard "
                 "streams.");
    return tools;
}
Json query(const Path &root, const string &name, const Json &params) {
    Json record;
    auto read_required = [&](const string &key, const string &action) {
        record = read_evidence(root, key);
        if (!record.is_object())
            fail("unavailable", "No local " + key + " evidence. Run " + action +
                                    " in the desired project selection.");
    };
    if (!params.is_object())
        fail("params", "expected an object");
    for (auto &[key, _] : params.items())
        if (name != "query" || (key != "kind" && key != "name" && key != "limit"))
            fail("params", "unrecognized parameter " + key);
    Json data, files = Json::object();
    auto graph = [&] {
        read_required("build", "cx build");
        for (const auto &u : record.at("units"))
            if (u.at("package") != "@std" && u.contains("sourceSha256"))
                files[u.at("source").get<string>()] = u.at("sourceSha256");
    };
    if (name == "metadata" || name == "graph") {
        graph();
        if (name == "metadata") {
            data = Json{{"host", record.at("host")},
                        {"compiler", record.at("compiler")},
                        {"plan", record.at("plan")}};
            for (auto &[id, p] : data["plan"]["packages"].items())
                p["config"].erase("scenarios");
        } else {
            data = Json::array();
            for (const auto &u : record.at("units")) {
                if (u.at("package") == "@std")
                    continue;
                data.push_back({{"package", u.at("package")},
                                {"group", u.at("group")},
                                {"label", u.at("label")},
                                {"module", u.at("module")},
                                {"imports", u.at("imports")},
                                {"action", u.at("key")}});
            }
        }
    } else if (name == "query") {
        string kind = params.at("kind"), symbol = params.at("name");
        if (params.contains("limit") && (!params.at("limit").is_number_integer() ||
                                         params.at("limit") < 1 || params.at("limit") > 1000))
            fail("params", "limit must be an integer from 1 to 1000");
        size_t limit = params.value("limit", 100u);
        if (symbol.empty())
            fail("params", "name must not be empty");
        Json rows;
        if (kind == "importers" || kind == "affected") {
            graph();
            const auto &plan = record.at("plan");
            rows = graph_rows(root, record, kind, symbol);
            data = {{"roots", plan.at("roots")},
                    {"target", plan.at("target")},
                    {"scope", kind == "importers" ? "Direct imports in recorded translation units"
                                                  : "Package dependency closure. Tests and units "
                                                    "are limited to the recorded build."}};
        } else if (kind == "resolutions") {
            read_required("latest/resolutions", "cx query resolutions <name>");
            files = record.at("files");
            rows = resolution_rows(record, symbol, limit + 1);
            data = {{"roots", record.at("roots")},
                    {"target", record.at("target")},
                    {"excluded", record.at("excluded")},
                    {"scope", record.at("scope")}};
        } else {
            read_required("latest/semantic", "cx inspect");
            files = record.at("files");
            rows = query_index(record, kind, symbol, limit + 1);
            data = {{"roots", record.at("roots")},
                    {"target", record.at("target")},
                    {"contextSchema", record.at("contextSchema")},
                    {"inputSchema", record.at("inputSchema")},
                    {"contexts", record.at("contexts")},
                    {"scope", record.at("scope")}};
            if (record.contains("sourceVerification"))
                data["sourceVerification"] = record.at("sourceVerification");
            data["inputValidation"] = record.at("inputValidation");
        }
        bool truncated = rows.size() > limit;
        if (truncated)
            rows.erase(rows.begin() + static_cast<Json::difference_type>(limit), rows.end());
        data.update({{"rows", std::move(rows)},
                     {"kind", kind},
                     {"name", symbol},
                     {"truncated", truncated}});
    } else if (name == "diagnostics") {
        read_required("latest/diagnostics", "cx diagnostics");
        data = Json::array();
        for (const auto &step : record.at("steps"))
            data.push_back({{"command", step.at("command")},
                            {"status", step.at("status")},
                            {"diagnostics", step.at("diagnostics")}});
    } else if (name == "tests") {
        read_required("latest/test", "cx test");
        data = {{"passed", record.at("passed")},
                {"failed", record.at("failed")},
                {"skipped", record.at("skipped")},
                {"cases", Json::object()}};
        for (auto &[id, row] : record.at("cases").items())
            data["cases"][id] = row.at("status");
    } else
        fail("method", "unknown read-only method");
    return {{"format", "cx-evidence/1"},
            {"schema", 1},
            {"method", name},
            {"snapshot", hash(record.dump())},
            {"provenance", "local cached evidence"},
            {"freshness", evidence_freshness(root, record, files)},
            {"data", std::move(data)}};
}

void account_for_edits(const Path &root, Json &response, const Json &files) {
    auto saved = snapshot(root);
    auto edited = apply_overlay(root, saved, files, true);
    auto changed = modified(saved, edited);
    auto &freshness = response["freshness"];
    freshness["unsaved"] = changed;
    freshness["editorSnapshot"] = hash(digests(edited).dump());
    if (!changed.empty())
        freshness["status"] = "stale";
}
// Local, explicit per-contract authorization. MCP and the default server never
// run project code. Each editor session owns a private, reusable trial cache.
struct Editor {
    std::map<string, string> permissions;
    std::map<string, int64_t> revisions;
    std::unique_ptr<Temp> scratch;
    Json evaluate(const Path &root, const Json &params) {
        if (!params.is_object())
            fail("params", "expected a scenario preview object");
        for (auto &[key, _] : params.items())
            if (key != "name" && key != "version" && key != "files" && key != "full")
                fail("params", "unknown preview key " + key);
        const auto name = params.at("name").get<string>();
        if (!permissions.contains(name))
            fail("method", "scenario execution is not authorized for this session");
        if (!params.at("version").is_number_integer())
            fail("params", "version must be an integer");
        int64_t version = params.at("version");
        if (version < 0 || (revisions.contains(name) && revisions.at(name) >= version))
            fail("params", "discarded an obsolete editor revision");
        revisions[name] = version;
        if (!scratch)
            scratch = std::make_unique<Temp>();
        Options trial;
        trial.command = "scenario";
        trial.action = "preview";
        trial.label = name;
        trial.trusted_digest = permissions.at(name);
        trial.full = params.value("full", false);
        auto response =
            preview_call(trial, root, params.value("files", Json::object()), scratch->dir / name);
        response["version"] = version;
        return response;
    }
};
Json request(const Path &root, const Json &message, bool mcp, bool &initialized, Editor &editor) {
    auto method = message.at("method").get<string>();
    auto params = message.value("params", Json::object());
    if (method == "ping")
        return Json::object();
    if (method == "initialize") {
        initialized = true;
        if (mcp)
            return {{"protocolVersion", "2025-06-18"},
                    {"capabilities", {{"tools", {{"listChanged", false}}}}},
                    {"serverInfo", {{"name", "cx"}, {"version", CX_VERSION}}}};
        Json result = {
            {"schema", 1}, {"name", "cx"}, {"version", CX_VERSION}, {"queries", descriptions()}};
        if (!editor.permissions.empty())
            result["preview"] = {{"method", "cx/v1/scenario/preview"},
                                 {"contracts", editor.permissions}};
        return result;
    }
    if (mcp) {
        if (!initialized)
            fail("protocol", "initialize the MCP session first");
        if (method == "tools/list")
            return {{"tools", descriptions()}};
        if (method == "tools/call") {
            auto tool = params.at("name").get<string>();
            if (!tool.starts_with("cx_"))
                fail("params", "unknown tool");
            try {
                auto result =
                    query(root, tool.substr(3), params.value("arguments", Json::object()));
                return {{"content", Json::array({{{"type", "text"}, {"text", result.dump()}}})},
                        {"structuredContent", result},
                        {"isError", false}};
            } catch (const internal::Failure &e) {
                if (e.code != "unavailable")
                    throw;
                return {{"content", Json::array({{{"type", "text"}, {"text", e.what()}}})},
                        {"isError", true}};
            }
        }
    } else if (method == "cx/v1/scenario/preview")
        return editor.evaluate(root, params);
    else if (method.starts_with("cx/v1/")) {
        auto files = params.value("files", Json(nullptr));
        if (!files.is_null())
            params.erase("files");
        auto result = query(root, method.substr(6), params);
        if (!files.is_null())
            account_for_edits(root, result, files);
        return result;
    }
    fail("method", "method is unavailable. This server only reads local CX snapshots");
}
} // namespace
int cached_query(const Options &opt, const CachedQuery &mode) {
    if (opt.workspace || !opt.selector.empty() || !opt.target.empty() || opt.cpp ||
        !opt.compiler.empty() || !opt.features.empty() || !opt.experiment.empty() ||
        opt.channel_preview || opt.force || opt.allow_tools || opt.release || opt.cuda ||
        opt.cudnn || opt.cublas || !opt.cuda_arch.empty() || opt.wasm_simd || opt.wasm_exceptions ||
        opt.wasm_reactor || !opt.wasm_exports.empty() || opt.asan || opt.ubsan || opt.tsan ||
        opt.isolated || opt.strict || opt.jobs || opt.timeout)
        fail("arguments", "--cached reads the last recorded selection. Omit build options.");
    auto root = service_root();
    auto result =
        query(root, "query", {{"kind", opt.query}, {"name", opt.arg}, {"limit", mode.limit}});
    if (!opt.overlay.empty())
        account_for_edits(root, result, load_overlay(opt.overlay));
    const auto status = result.at("freshness").at("status").get<string>();
    const bool blocked = mode.require_match && status != "recorded-inputs-match";
    if (blocked) {
        result["data"] = nullptr;
        result["ok"] = false;
        result["exitCode"] = 1;
    }
    if (opt.json)
        std::cout << result.dump(2) << "\n";
    else {
        std::cout << status << "  " << result.at("snapshot").get<string>() << "\n"
             << result.at("freshness").at("scope").get<string>() << "\n";
        if (blocked)
            std::cerr << "Rerun the non-cached query to refresh this selection.\n";
        else {
            for (const auto &row : result.at("data").at("rows"))
                std::cout << row.dump() << "\n";
            if (result.at("data").at("truncated").get<bool>())
                std::cerr << "Results truncated. Raise --limit to see more rows.\n";
        }
    }
    return blocked ? 1 : 0;
}
int project_service(const Options &o) {
    if (o.command == "dap") {
        const auto backend=o.protocol_backend.empty() ? string("cxdap") : o.protocol_backend;
        if (backend == "cxdap") {
            if (!o.protocol_adapter.empty()) fail("dap", "--adapter selects an explicit external compatibility backend");
            return debug::cxdap(o);
        }
        if ((!o.protocol_transport.empty() && o.protocol_transport != "stdio") || !o.protocol_endpoint.empty())
            fail("dap", "IPC is available for the local CXDAP backend");
        if (backend!="gdb" && backend!="lldb" && backend!="msvc") fail("dap","unknown debugger backend");
        if (backend=="msvc" && o.protocol_adapter.empty()) fail("dap","MSVC debugging needs an explicitly installed external adapter");
        const auto program=o.protocol_adapter.empty() ? tool(backend=="lldb" ? "lldb-dap" : "gdb") : path(o.protocol_adapter);
        Strings arguments=backend=="gdb" ? Strings{"-nx","-q","--interpreter=dap"} : Strings{};
#ifdef _WIN32
        return run_process(program,arguments,fs::current_path(),false).status;
#else
        const auto executable=u8(program);
        std::vector<char*> argv{const_cast<char*>(executable.c_str())};
        for (const auto& argument : arguments) argv.push_back(const_cast<char*>(argument.c_str()));
        argv.push_back(nullptr);
        ::execv(executable.c_str(),argv.data());
        fail("dap","cannot launch the selected debugger adapter");
#endif
    }
    auto root = service_root();
    Editor editor;
    if (o.command == "serve")
        for (auto &name : o.replays) {
            auto file = scenario_directory(root, name) / "scenario.json";
            if (!fs::is_regular_file(file) || fs::is_symlink(file))
                fail("scenario", "missing scenario " + name);
            auto doc = Json::parse(read(file));
            check_scenario(doc);
            if (doc.at("name") != name)
                fail("scenario", "mismatched scenario name");
            editor.permissions[name] = hash(doc.dump());
        }
    bool initialized = false;
    string line;
    while (std::getline(std::cin, line)) {
        Json id = nullptr, reply = {{"jsonrpc", "2.0"}};
        bool notification = false;
        auto error = [&](int code, const string &reason) {
            reply["error"] = {{"code", code}, {"message", reason}};
        };
        try {
            if (line.size() > 1024 * 1024)
                fail("params", "message exceeds 1 MiB");
            auto msg = Json::parse(line, nullptr, false);
            if (msg.is_discarded())
                error(-32700, "invalid JSON");
            else if (!msg.is_object() || !msg.contains("method") || !msg.at("method").is_string() ||
                     !msg.contains("jsonrpc") || msg.at("jsonrpc") != "2.0")
                error(-32600, "invalid request");
            else {
                notification = !msg.contains("id");
                if (!notification)
                    id = msg.at("id");
                if (!id.is_null() && !id.is_number_integer() && !id.is_string()) {
                    id = nullptr;
                    error(-32600, "invalid id");
                } else if (!notification)
                    reply["result"] = request(root, msg, o.command == "mcp", initialized, editor);
            }
        } catch (const internal::Failure &e) {
            error(e.code == "params" ? -32602 : e.code == "method" ? -32601 : -32000, e.what());
        } catch (const Json::exception &e) {
            error(-32602, e.what());
        } catch (const std::exception &e) {
            error(-32603, e.what());
        }
        if (notification)
            continue;
        reply["id"] = id;
        std::cout << reply.dump(-1, ' ', false, Json::error_handler_t::replace) << "\n" << std::flush;
    }
    return 0;
}
} // namespace cx
