#include "output.hpp"
#include "diagnostic.hpp"
#include "cross.hpp"
#include "wasm.hpp"
#include "codec.hpp"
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
    try {
        Json value = data;
        static_cast<void>(value.dump());
        event[name] = std::move(value);
        event[name + "Encoding"] = "utf-8";
    } catch (const Json::type_error &) {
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
        cout << json_text(checked);
    } else
        cout << json_text(data);
}

namespace {
string selection_key(const Plan &p, const Options &o) {
    bool dev = std::any_of(p.nodes.begin(), p.nodes.end(),
                           [](auto &item) { return !item.second.dev_deps.empty(); });
    return request_key(p.target, p.roots, o) + (dev ? "/dev" : "");
}
Json previous_packages(const string &bytes, const string &key) {
    if (bytes.empty())
        return Json::object();
    auto doc = Json::parse(bytes, nullptr, false);
    if (!doc.is_object() || !doc.contains("requests") || !doc.at("requests").is_object())
        fail("lock", "cannot read the previous lock for comparison");
    const auto &requests = doc.at("requests");
    return requests.contains(key) ? requests.at(key).at("packages") : Json::object();
}
} // namespace
Json dependency_graph(const Plan &plan, const Options &o) {
    auto result = plan.data();
    result["format"] = "cx-dependencies/1";
    result["schema"] = 1;
    result["command"] = o.command;
    result["request"] = selection_key(plan, o);
    result["status"] = plan.issues.empty() ? "resolved" : "blocked";
    auto file = plan.root / "cx.lock";
    auto previous = previous_packages(
        fs::is_regular_file(file) && !fs::is_symlink(file) ? read(file) : "", result.at("request"));
    auto resolved = lock_packages(plan);
    Json edges = Json::array(), paths = Json::array();
    for (auto &[id, n] : plan.nodes) {
        auto &output = result["packages"][id];
        output["selectedVersion"] = n.cfg.at("version");
        if (n.registry.contains("upstream") && n.registry.contains("model") && !n.dir.empty()) {
            auto source = (n.dir / "src").lexically_relative(plan.root);
            if (!source.empty() && *source.begin() != "..")
                output["sourceRoot"] = u8(source);
        }
        output["sourceKind"] = n.registry.is_null() ? "workspace" : "registry";
        bool pinned = previous.contains(id) && previous.at(id) == resolved.at(id);
        output["matchesLock"] = pinned;
        output["reason"] = n.registry.is_null() ? "local project"
                           : pinned             ? "satisfies constraints at locked release"
                                                : "compatible release chosen by solver";
        auto append = [&](const string &to, const string &table, const string &role) {
            auto &child = plan.nodes.at(to);
            auto name = child.registry.is_null() ? child.alias : child.cfg.at("name").get<string>();
            if (!n.registry.is_null())
                for (auto &[alias, binding] : n.registry.at("release").at("dependencies").items())
                    if (binding.is_object() && binding.contains("name") &&
                        binding.at("name") == child.cfg.at("name"))
                        name = alias;
            auto constraints = n.cfg.value(table, Json::object());
            if (child.registry.contains("upstream")) {
                auto &src = child.registry.at("upstream");
                for (auto &[key, value] : constraints.items())
                    if (value == src.at("request"))
                        name = key;
            }
            Json requirement =
                constraints.contains(name) ? constraints.at(name) : Json("workspace");
            Json row = {{"from", id},
                        {"to", to},
                        {"alias", name},
                        {"role", role},
                        {"constraint", requirement},
                        {"selected", child.cfg.at("version")}};
            if (n.cfg.contains("origins") && n.cfg.at("origins").contains(name))
                row["origin"] = n.cfg.at("origins").at(name);
            if (!n.registry.is_null() &&
                n.registry.at("release").at("dependencies").contains(name) &&
                n.registry.at("release").at("dependencies").at(name).contains("version"))
                row["publishedPin"] =
                    n.registry.at("release").at("dependencies").at(name).at("version");
            edges.push_back(std::move(row));
        };
        for (auto &child : n.deps) {
            bool hidden = std::find(n.private_deps.begin(), n.private_deps.end(), child) !=
                          n.private_deps.end();
            append(child, hidden ? "privateDependencies" : "dependencies",
                   hidden ? "private" : "public");
        }
        for (auto &child : n.dev_deps)
            append(child, "devDependencies", "dev");
        for (auto &child : n.tools)
            append(child, "buildDependencies", "build");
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
        for (auto &edge : edges)
            children[edge.at("from")].push_back(edge.at("to"));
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

Json resolution_event(const Plan &p, const Options &o, const Compiler &cc, const string &before) {
    auto key = selection_key(p, o);
    auto old = previous_packages(before, key);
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
                   {"command", o.command},
                   {"status", o.dry ? "preview" : "resolved"},
                   {"request", key},
                   {"target", p.target.id},
                   {"roots", p.roots},
                   {"compiler", cc.data()},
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
