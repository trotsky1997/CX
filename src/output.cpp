#include "output.hpp"
#include <iostream>
#include "package_action_graph.hpp"
#include "cli_paths.hpp"
#include "diagnostic.hpp"
#include "cross.hpp"
#include "wasm.hpp"
#include "codec.hpp"
#include "../support/cx/core/text.hpp"
#include <algorithm>
#include <functional>

namespace cx {
string json_text(const Json &data, bool compact) {
    return data.dump(compact ? -1 : 2, ' ', false, Json::error_handler_t::replace) + "\n";
}
Json failure(const string &command, const string &code, const string &message, int exit_code) {
    static const std::set<string> blocks = {
        "blocked", "permission", "missing-input", "unavailable", "unsupported", "pin",
        "target",  "lock",       "offline",       "safety",      "busy"};
    Json diagnostics = Json::array();
    if ((code == "compiler" || code == "cppfront") && message.size() <= 4 * 1024 * 1024) {
        try {
            diagnostics = compiler_messages(message);
            if (code == "cppfront")
                for (auto &row : diagnostics)
                    if (row.value("code", "compiler") == "compiler")
                        row["code"] = "cppfront";
        } catch (const std::exception &) {
        }
    }
    if (diagnostics.empty())
        diagnostics.push_back({{"severity", "error"}, {"code", code}, {"message", message}});
    return {{"format", "cx-error/1"},
            {"schema", 1},
            {"ok", false},
            {"command", command},
            {"status", blocks.contains(code) ? "blocked"
                       : code == "arguments" ? "invalid"
                       : code == "stale"     ? "stale"
                                             : "failed"},
            {"exitCode", exit_code},
            {"error", {{"code", code}, {"message", message}}},
            {"diagnostics", std::move(diagnostics)}};
}
static void attach_stream(Json &event, const string &name, const string &data) {
    if (TextView::check(std::string_view(data))) {
        event[name] = data;
        event[name + "Encoding"] = "utf-8";
    } else {
        event[name] = base64(data);
        event[name + "Encoding"] = "base64";
    }
}
Json process_event(const Options &o, const internal::ProcessResult &execution, double wall_ms) {
    Json result = {{"schema", 1},
                   {"format", "cx-process/1"},
                   {"command", o.command},
                   {"ok", execution.status == 0},
                   {"status", execution.status ? "failed" : "passed"},
                   {"exitCode", execution.status},
                   {"elapsedMs", wall_ms},
                   {"sandbox", o.isolated},
                   {"host", host().id},
                   {"target", o.target.empty() ? host().id : o.target},
                   {"runner", target_runner(o.target)}};
    if (wasm_target(o.target)) {
        result["wasm"] = {{"network", false},
                          {"directories", o.wasi_dirs.size()},
                          {"environmentVariables", o.wasi_env.size()},
                          {"invoke", o.wasm_invoke},
                          {"fuel", o.wasm_fuel},
                          {"memoryBytes", o.wasm_memory}};
    }
    if (o.timeout)
        result["timeoutSeconds"] = o.timeout;
    attach_stream(result, "stdout", execution.out);
    attach_stream(result, "stderr", execution.err);
    return result;
}
void compiler_diagnostics(const Path &root, Json &unit, const string &messages, bool restore,
                          const Json &structured) {
    auto key = unit.at("key").get<string>();
    auto record = "compiler-messages-v2/" + key;
    bool hit = unit.at("cached");
    if (!hit) {
        Json rows = Json::array();
        if (!messages.empty()) {
            try {
                rows = structured.is_array() ? structured : diagnostic_rows("compiler", messages);
            } catch (const std::exception &) {
                rows = Json::array();
            }
            if (rows.empty())
                rows.push_back({{"severity", "unparsed"},
                                {"message", messages.substr(0, 16384)},
                                {"code", "compiler"}});
            // The source may be in a non-UTF-8 locale.
            rows = Json::parse(json_text(rows, true));
        }
        if (!key.empty())
            save_snapshot(root, record,
                          {{"messages", rows}, {"checksum", hash(record + rows.dump())}});
        unit["diagnosticSource"] = "compiler";
        if (!rows.empty())
            unit["diagnostics"] = std::move(rows);
    } else if (restore) {
        auto cached = key.empty() ? Json(nullptr) : load_snapshot(root, record);
        if (cached.is_object() && cached.contains("messages") && cached.at("messages").is_array() &&
            cached.value("checksum", "") == hash(record + cached.at("messages").dump())) {
            unit["diagnosticSource"] = "cache";
            if (!cached.at("messages").empty())
                unit["diagnostics"] = std::move(cached.at("messages"));
        } else
            unit["diagnosticSource"] = "unavailable";
    }
}
void build_diagnostics(Json &data) {
    Json rows = Json::array();
    size_t unknown = 0;
    for (auto &u : data.at("units")) {
        if (u.value("diagnosticSource", "unavailable") == "unavailable")
            ++unknown;
        if (u.contains("diagnostics"))
            for (auto row : u.at("diagnostics")) {
                row["unit"] = u.at("label");
                row["group"] = u.at("group");
                rows.push_back(std::move(row));
            }
    }
    data["diagnostics"] = std::move(rows);
    data["diagnosticSchema"] = "cx.diagnostics.v1";
    data["diagnosticScope"] = {{"stage", "translation units"}, {"unavailableUnits", unknown}};
}
void build_event(const Options &opt, const Json &data) {
    if (!opt.json || (opt.command != "build" && opt.command != "check"))
        return;
    if (opt.target_report) {
        (*opt.target_report)["build"] = data;
        return;
    }
    if (opt.command == "check") {
        auto checked = data;
        checked["format"] = "cx-check/1";
        checked["command"] = "check";
        checked["status"] = "passed";
        checked["ok"] = true;
        checked["exitCode"] = 0;
        checked["scope"] =
            "compiler checks and required module interfaces; no final application link";
        std::cout << json_text(checked);
    } else
        std::cout << json_text(data);
}

namespace {
string selection_key(const Plan &p, const Options &o) {
    if(!p.lock_request.empty())return p.lock_request;
    bool dev = std::any_of(p.nodes.begin(), p.nodes.end(),
                           [](auto &item) { return !item.second.dev_deps.empty(); });
    return request_key(p.target, p.roots, o) + (dev ? "/dev" : "");
}

} // namespace
Json dependency_graph(const Plan &plan, const Options &o) {
    auto result = plan.data();
    result["format"] = "cx-dependencies/1";
    result["schema"] = 1;
    result["command"] = cli::canonical_command(o.command);
    result["request"] = selection_key(plan, o);
    result["packageActionGraph"]=package_action_graph(plan,result.at("request").get<string>());
    result["status"]=result.at("packageActionGraph").at("status");
    const auto& previous=plan.selected_lock_packages;
    auto resolved=lock_packages(plan);
    Json edges=plan.dependency_edges, paths=Json::array();
    for (const auto& [id,n]:plan.nodes) {
        auto& output=result["packages"][id];
        output["selectedVersion"]=n.cfg.at("version");
        if(n.registry.contains("upstream") && n.registry.contains("model") && !n.dir.empty()){
            const auto source=(n.dir/"src").lexically_relative(plan.root);
            if(!source.empty() && *source.begin()!="..")output["sourceRoot"]=u8(source);
        }
        output["sourceKind"]=n.registry.is_null()?"workspace":"registry";
        const bool pinned=previous.is_object() && previous.contains(id) && previous.at(id)==resolved.at(id);
        output["matchesLock"]=pinned;
        output["reason"]=n.registry.is_null()?"local project":
                         pinned?"satisfies constraints at locked release":"compatible release chosen by solver";
    }
    if(result.at("status")=="blocked"){
        result["edges"]=std::move(edges);
        return result;
    }
    if (o.command == "why") {
        result["subject"] = o.arg;
        // Walk only ancestors of the requested node. A compact diamond can have
        // exponentially many paths. The edge list remains complete on truncation.
        std::set<string> matching, reachable;
        for (auto &[id, n] : plan.nodes)
            if (id == o.arg || n.alias == o.arg || n.cfg.at("name") == o.arg ||
                (n.registry.contains("upstream") &&
                 n.registry.at("upstream").value("alias", "") == o.arg))
                matching.insert(id);
        if (matching.empty())
            fail("why", o.arg + " is not in the selected dependency graph");
        reachable = matching;
        std::map<string, Strings> children;
        for (const auto &edge : edges)
            children[edge.at("from")].push_back(edge.at("to"));
        for(auto& [_,list]:children){std::sort(list.begin(),list.end());list.erase(std::unique(list.begin(),list.end()),list.end());}
        for (auto &id : plan.order)
            for (auto &child : children[id])
                if (reachable.contains(child))
                    reachable.insert(id);
        Strings path;
        bool truncated = false;
        std::function<void(const string &)> walk = [&](auto &id) {
            if (!reachable.contains(id) || truncated)
                return;
            if (paths.size() >= 4096) {
                truncated = true;
                return;
            }
            path.push_back(id);
            if (matching.contains(id))
                paths.push_back(path);
            for (auto &child : children[id])
                walk(child);
            path.pop_back();
        };
        for (auto &id : plan.roots)
            walk(id);
        result["paths"] = std::move(paths);
        result["truncated"] = truncated;
    }
    result["edges"] = std::move(edges);
    return result;
}

Json resolution_event(const Plan &p, const Options &o, const Compiler *cc, const string &before,const Json *graph) {
    auto key = selection_key(p, o);
    const Json old=p.selected_lock_packages.is_object()?p.selected_lock_packages:Json::object();
    Json packages = Json::object(), changes = Json::array(), sources = Json::object();
    for (auto &[id, n] : p.nodes) {
        auto version = n.cfg.at("version").get<string>();
        packages[id] = {{"version", version},
                        {"name", n.cfg.at("name")},
                        {"role", n.is_host ? "host" : "target"}};
        if (!n.registry.is_null()) {
            auto digest = n.registry.at("release").at("source").at("sha256");
            packages[id]["sha256"] = digest;
            if (n.registry.contains("upstream"))
                packages[id]["upstream"] = n.registry.at("upstream");
            sources[id] = digest;
        }
        Json prior = old.contains(id) ? old.at(id).at("config").at("version") : Json(nullptr);
        if (prior != version || (old.contains(id) && old.at(id).at("registry") != n.registry))
            changes.push_back({{"package", id},
                               {"before", prior},
                               {"after", version},
                               {"action", prior.is_null() ? "add" : "update"}});
    }
    for (auto &[id, entry] : old.items())
        if (!p.nodes.contains(id))
            changes.push_back({{"package", id},
                               {"before", entry.at("config").at("version")},
                               {"after", nullptr},
                               {"action", "remove"}});
    Json result = {{"format", "cx-resolution/1"},
                   {"schema", 1},
                   {"command", cli::canonical_command(o.command)},
                   {"status", o.dry ? "preview" : "resolved"},
                   {"request", key},
                   {"target", p.target.id},
                   {"roots", p.roots},
                   {"compiler", cc?cc->data():Json(nullptr)},
                   {"packageOnly", cc==nullptr},
                   {"packageActionGraph",graph?*graph:package_action_graph(p,key)},
                   {"edges",p.dependency_edges},{"resolverWork",p.resolver_work},
                   {"packages", packages},
                   {"sources", sources},
                   {"changes", changes},
                   {"dryRun", o.dry},
                   {"offline", o.offline},
                   {"locked", o.locked}};
    auto after = o.dry ? before : read(p.root / "cx.lock");
    result["lock"] = {{"changed", after != before},
                      {"sha256", after.empty() ? Json(nullptr) : Json(hash(after))}};
    if (!o.source.empty())
        result["importedFrom"] = o.source;
    if (!o.out.empty() && o.command == "fetch") {
        auto file = fs::absolute(path(o.out)) / "bundle.json";
        result["bundle"] = {
            {"manifest", u8(file)}, {"sha256", file_hash(file)}, {"withSdk", o.with_sdk}};
    }
    return result;
}
} // namespace cx
