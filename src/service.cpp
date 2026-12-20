#include "service.hpp"
#include "scenario.hpp"
#include "snapshot.hpp"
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
        "Look up a symbol by exact name, qualified name or Clang USR in the last local semantic "
        "index.",
        {{"kind",
          {{"type", "string"},
           {"enum",
            Strings{"symbol", "references", "implementations", "calls", "callers", "callees",
                    "overloads", "layout", "constants", "constraints", "annotations"}}}},
         {"name", {{"type", "string"}, {"minLength", 1}}},
         {"limit", {{"type", "integer"}, {"minimum", 1}, {"maximum", 1000}}}},
        {"kind", "name"});
    add("diagnostics", "Read recorded diagnostics. Does not compile or run a project.");
    add("tests", "Read test status without disclosing scenario arguments, observations or standard "
                 "streams.");
    return tools;
}
Json freshness(const Path &root, const Json &files) {
    Strings changed, unknown;
    size_t checked = 0;
    for (auto &[name, digest] : files.items()) {
        auto file = path(name);
        if (!file.is_absolute())
            file = root / file;
        if (!inside(root, file) || fs::is_symlink(file)) {
            unknown.push_back(name);
            continue;
        }
        ++checked;
        if (!fs::is_regular_file(file) || file_hash(file) != digest.get<string>())
            changed.push_back(name);
    }
    return {{"status", !changed.empty() ? "stale"
                       : checked        ? "recorded-sources-match"
                                        : "unchecked"},
            {"checked", checked},
            {"changed", changed},
            {"unverified", unknown},
            {"scope", "recorded source files only. New files, headers and environment may differ"}};
}
Json query(const Path &root, const string &name, const Json &params) {
    auto read_required = [&](const string &key, const string &action) {
        auto doc = read_evidence(root, key);
        if (!doc.is_object())
            fail("unavailable", "No local " + key + " evidence. Run " + action +
                                    " in the desired project selection.");
        return doc;
    };
    if (!params.is_object())
        fail("params", "expected an object");
    for (auto &[key, _] : params.items())
        if (name != "query" || (key != "kind" && key != "name" && key != "limit"))
            fail("params", "unrecognized parameter " + key);
    Json data, files = Json::object();
    string evidence;
    if (name == "metadata" || name == "graph") {
        auto graph = read_required("build", "cx build");
        evidence = hash(graph.dump());
        if (name == "metadata") {
            data = Json{{"host", graph.at("host")},
                        {"compiler", graph.at("compiler")},
                        {"plan", graph.at("plan")}};
            for (auto &[id, p] : data["plan"]["packages"].items())
                p["config"].erase("scenarios");
        } else
            data = Json::array();
        for (auto &u : graph.at("units")) {
            if (u.at("package") == "@std")
                continue;
            if (u.contains("sourceSha256"))
                files[u.at("source").get<string>()] = u.at("sourceSha256");
            if (name == "graph")
                data.push_back({{"package", u.at("package")},
                                {"group", u.at("group")},
                                {"label", u.at("label")},
                                {"module", u.at("module")},
                                {"imports", u.at("imports")},
                                {"action", u.at("key")}});
        }
    } else if (name == "query") {
        auto index = read_required("latest/semantic", "cx inspect");
        evidence = hash(index.dump());
        files = index.at("files");
        string kind = params.at("kind"), symbol = params.at("name");
        int limit = params.value("limit", 100);
        if (symbol.empty() || limit < 1 || limit > 1000)
            fail("params", "invalid symbol or limit");
        auto rows = query_index(index, kind, symbol, static_cast<size_t>(limit) + 1);
        bool truncated = rows.size() > static_cast<size_t>(limit);
        if (truncated)
            rows.erase(rows.end() - 1);
        data = {{"rows", std::move(rows)},
                {"roots", index.at("roots")},
                {"scope", index.at("scope")},
                {"truncated", truncated}};
    } else if (name == "diagnostics") {
        auto results = read_required("latest/diagnostics", "cx diagnostics");
        evidence = hash(results.dump());
        data = Json::array();
        for (auto &step : results.at("steps"))
            data.push_back({{"command", step.at("command")},
                            {"status", step.at("status")},
                            {"diagnostics", step.at("diagnostics")}});
    } else if (name == "tests") {
        auto results = read_required("latest/test", "cx test");
        evidence = hash(results.dump());
        data = {{"passed", results.at("passed")},
                {"failed", results.at("failed")},
                {"skipped", results.at("skipped")},
                {"cases", Json::object()}};
        for (auto &[id, row] : results.at("cases").items())
            data["cases"][id] = row.at("status");
    } else
        fail("method", "unknown read-only method");
    return {{"schema", 1},
            {"snapshot", evidence},
            {"provenance", "local cached evidence"},
            {"freshness", freshness(root, files)},
            {"data", data}};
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
            } catch (const Error &e) {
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
        if (!files.is_null()) {
            auto saved = snapshot(root);
            auto edited = apply_overlay(root, saved, files, true);
            auto changed = modified(saved, edited);
            result["freshness"]["unsaved"] = changed;
            result["freshness"]["editorSnapshot"] = hash(digests(edited).dump());
            if (!changed.empty())
                result["freshness"]["status"] = "stale";
        }
        return result;
    }
    fail("method", "method is unavailable. This server only reads local CX snapshots");
}
} // namespace
int project_service(const Options &o) {
    if (o.command == "dap") {
        auto program = u8(tool("gdb"));
#ifdef _WIN32
        return run_process(path(program), {"-nx", "-q", "--interpreter=dap"}, fs::current_path(),
                           false)
            .status;
#else
        ::execl(program.c_str(), program.c_str(), "-nx", "-q", "--interpreter=dap",
                static_cast<char *>(nullptr));
        fail("dap", "cannot launch the GDB adapter");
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
        } catch (const Error &e) {
            error(e.code == "params" ? -32602 : e.code == "method" ? -32601 : -32000, e.what());
        } catch (const Json::exception &e) {
            error(-32602, e.what());
        } catch (const std::exception &e) {
            error(-32603, e.what());
        }
        if (notification)
            continue;
        reply["id"] = id;
        cout << reply.dump(-1, ' ', false, Json::error_handler_t::replace) << "\n" << std::flush;
    }
    return 0;
}
} // namespace cx
