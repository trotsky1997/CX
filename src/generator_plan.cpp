// SPDX-License-Identifier: Apache-2.0
#include "native_workflow.hpp"
#include "native_capnp_workflow.hpp"

#include <algorithm>
#include <cctype>
#include <cstdint>
#include <set>
#include <string>
#include <unordered_map>
#include <utility>
#include <vector>

namespace cx {
namespace {

struct PlannedAction {
    std::string id;
    std::string program;
    Strings arguments;
    Path directory;
    Strings inputs;
    Strings outputs;
    Strings dependencies;
    Json environment = Json::object();
    Json origin = Json::object(), provenance = Json::object();
    string builtin;
    Json capnp = Json::object();
    Strings order_only;
    std::string depfile;
    bool always = false, restat = false;
    std::size_t source_index = 0;
};

bool has_control(const std::string& value) {
    return std::any_of(value.begin(), value.end(), [](unsigned char c) {
        return c < 0x20 || c == 0x7f;
    });
}

std::string field_string(const Json& object, const char* key, const std::string& where,
                         bool required = true) {
    const auto it = object.find(key);
    if (it == object.end()) {
        if (required) fail("generator-plan-field", where + ": missing " + key);
        return {};
    }
    if (!it->is_string()) fail("generator-plan-type", where + ": " + key + " must be a string");
    auto value = it->get<std::string>();
    if (value.empty() || has_control(value))
        fail("generator-plan-value", where + ": " + key + " is empty or contains control characters");
    return value;
}

Strings string_array(const Json& object, const char* key, const std::string& where,
                     bool required = true) {
    const auto it = object.find(key);
    if (it == object.end()) {
        if (required) fail("generator-plan-field", where + ": missing " + key);
        return {};
    }
    if (!it->is_array()) fail("generator-plan-type", where + ": " + key + " must be an array");
    if (it->size() > 4096) fail("generator-plan-limit", where + ": too many " + key);
    Strings result;
    for (const auto& item : *it) {
        if (!item.is_string()) fail("generator-plan-type", where + ": " + key + " entries must be strings");
        auto value = item.get<std::string>();
        if (value.empty() || has_control(value))
            fail("generator-plan-value", where + ": invalid entry in " + key);
        result.push_back(std::move(value));
    }
    return result;
}

Path declared_relative(const std::string& raw, const std::string& where) {
    Path p = path(raw);
    if (p.empty() || p.is_absolute() || p.has_root_name() || p.has_root_directory())
        fail("generator-plan-path", where + ": path must be relative to the declared root");
    p = p.lexically_normal();
    for (const auto& part : p) {
        if (part == "..") fail("generator-plan-path", where + ": path escapes the declared root");
    }
    if (p.empty() || p == ".") fail("generator-plan-path", where + ": path must name a file or directory");
    return p;
}

} // namespace

Json generator_plan(const Path& root, const Json& specification) {
    if (!specification.is_object()) fail("generator-plan-type", "specification must be an object");
    const auto actions_it = specification.find("actions");
    if (actions_it == specification.end() || !actions_it->is_array())
        fail("generator-plan-field", "specification.actions must be an array");
    if (actions_it->size() > 256) fail("generator-plan-limit", "at most 256 generator actions are allowed");

    const Path normalized_root = root.lexically_normal();
    std::vector<PlannedAction> parsed;
    std::unordered_map<std::string, std::size_t> by_id;
    std::unordered_map<std::string, std::string> output_owner;
    std::size_t total_inputs = 0;
    std::size_t total_outputs = 0;
    for (std::size_t i = 0; i < actions_it->size(); ++i) {
        const auto& item = (*actions_it)[i];
        const std::string loc = "actions[" + std::to_string(i) + "]";
        if (!item.is_object()) fail("generator-plan-type", loc + " must be an object");
        PlannedAction a;
        a.source_index = i;
        a.id = field_string(item, "id", loc);
        a.builtin = item.contains("builtin") ? field_string(item, "builtin", loc) : string{};
        if (!a.builtin.empty() && a.builtin != "capnp") fail("generator-plan-builtin", loc + ": unsupported builtin generator");
        a.program = a.builtin.empty() ? field_string(item, "program", loc) : string("cx:builtin-capnp");
        if (!a.builtin.empty() && item.contains("program") && item.at("program") != a.program) fail("generator-plan-builtin", loc + ": a builtin cannot select an external program");
        if (by_id.contains(a.id)) fail("generator-plan-duplicate-id", loc + ": duplicate action id " + a.id);
        by_id.emplace(a.id, i);
        a.arguments = string_array(item, "arguments", loc, a.builtin.empty());
        if (!a.builtin.empty() && !a.arguments.empty()) fail("generator-plan-builtin", loc + ": builtin capnp uses its structured configuration");
        const string directory = item.contains("directory")
            ? field_string(item, "directory", loc) : string(".");
        a.directory = directory == "." ? Path(".")
            : declared_relative(directory, loc + ".directory");
        a.inputs = string_array(item, "inputs", loc, a.builtin.empty());
        a.outputs = string_array(item, "outputs", loc);
        if (!a.builtin.empty()) {
            if (!item.contains("capnp")) fail("generator-plan-builtin", loc + ": builtin capnp requires capnp configuration");
            if (a.directory != Path(".")) fail("generator-plan-builtin", loc + ": builtin capnp identities are relative to the generator root");
            a.capnp = item.at("capnp");
            const auto generated = builtin_capnp_files(normalized_root, a.capnp);
            const std::set<string> declared(a.outputs.begin(), a.outputs.end());
            const auto files = generated.at("outputs").get<Strings>();
            if (declared != std::set<string>(files.begin(), files.end())) fail("generator-plan-builtin", loc + ": declared outputs differ from actual Capnp header/module paths");
            for (const auto& input : generated.at("inputs"))
                if (std::find(a.inputs.begin(), a.inputs.end(), input.get<string>()) == a.inputs.end()) a.inputs.push_back(input.get<string>());
        }
        if (item.contains("always")) {
            if (!item.at("always").is_boolean())
                fail("generator-plan-type", loc + ".always must be boolean");
            a.always = item.at("always").get<bool>();
        }
        if (item.contains("restat")) {
            if (!item.at("restat").is_boolean()) fail("generator-plan-type",loc+".restat must be boolean");
            a.restat=item.at("restat").get<bool>();
        }
        a.dependencies = string_array(item, "dependsOn", loc, a.builtin.empty());
        a.order_only = string_array(item, "orderOnly", loc, false);
        a.origin = item.value("origin", Json::object());
        a.provenance = item.value("provenance", Json::object());
        total_inputs += a.inputs.size(); total_outputs += a.outputs.size();
        if (total_inputs > 8192 || total_outputs > 4096)
            fail("generator-plan-limit", "plan exceeds bounded input/output count");
        for (auto& value : a.inputs) value = u8(declared_relative(value, loc + ".inputs"));
        for (auto& value : a.order_only) value = u8(declared_relative(value, loc + ".orderOnly"));
        for (auto& value : a.outputs) {
            value = u8(declared_relative(value, loc + ".outputs"));
            if (output_owner.contains(value)) fail("generator-plan-duplicate-output", "multiple actions declare output " + value);
            output_owner.emplace(value, a.id);
        }
        if (a.outputs.empty() && !a.always)
            fail("generator-plan-output", loc + ": at least one output is required unless always=true");
        if (const auto it = item.find("depfile"); it != item.end()) {
            if (!it->is_string()) fail("generator-plan-type", loc + ".depfile must be a string");
            a.depfile = u8(declared_relative(it->get<std::string>(), loc + ".depfile"));
        }
        if (const auto it = item.find("environment"); it != item.end()) {
            if (!it->is_object() || it->size() > 128) fail("generator-plan-type", loc + ".environment must be an object with at most 128 entries");
            for (auto e = it->begin(); e != it->end(); ++e) {
                if (e.key().empty() || has_control(e.key()) || !e.value().is_string())
                    fail("generator-plan-value", loc + ": invalid environment entry");
                const auto value = e.value().get<std::string>();
                if (has_control(value)) fail("generator-plan-value", loc + ": environment value contains control characters");
                a.environment[e.key()] = value;
            }
        }
        parsed.push_back(std::move(a));
    }

    for (auto& action : parsed) {
        auto infer = [&](const Strings& paths) {
            for (const auto& file : paths) {
                const auto owner = output_owner.find(file);
                if (owner == output_owner.end() || owner->second == action.id) continue;
                if (std::find(action.dependencies.begin(), action.dependencies.end(), owner->second) ==
                    action.dependencies.end())
                    action.dependencies.push_back(owner->second);
            }
        };
        infer(action.inputs);
        infer(action.order_only);
    }

    for (const auto& a : parsed) {
        for (const auto& dep : a.dependencies)
            if (!by_id.contains(dep)) fail("generator-plan-dependency", "action " + a.id + " depends on unknown action " + dep);
    }
    std::vector<unsigned char> state(parsed.size(), 0);
    std::vector<std::size_t> order;
    auto visit = [&](auto&& self, std::size_t index) -> void {
        if (state[index] == 1) fail("generator-plan-cycle", "dependency cycle includes action " + parsed[index].id);
        if (state[index] == 2) return;
        state[index] = 1;
        for (const auto& dep : parsed[index].dependencies) self(self, by_id.at(dep));
        state[index] = 2;
        order.push_back(index);
    };
    for (std::size_t i = 0; i < parsed.size(); ++i) visit(visit, i);

    Json result = Json::object();
    result["schema"] = "cx-generated-plan/1";
    result["root"] = u8(normalized_root);
    result["actions"] = Json::array();
    result["outputs"] = Json::array();
    for (const auto index : order) {
        const auto& a = parsed[index];
        Json action = {{"id", a.id}, {"program", a.program}, {"arguments", a.arguments},
                       {"directory", u8(a.directory)}, {"inputs", a.inputs}, {"outputs", a.outputs},
                       {"dependsOn", a.dependencies}, {"environment", a.environment}, {"always", a.always},
                       {"origin", a.origin}, {"provenance", a.provenance}, {"orderOnly", a.order_only},
                       {"source", {{"specification", "actions"}, {"index", a.source_index}}}};
        if (!a.depfile.empty()) action["depfile"] = a.depfile;
        if (!a.builtin.empty()) { action["builtin"] = a.builtin; action["capnp"] = a.capnp; }
        if (a.restat) action["restat"] = true;
        result["actions"].push_back(std::move(action));
        for (const auto& output : a.outputs)
            result["outputs"].push_back({{"path", output}, {"action", a.id}});
    }
    return result;
}

} // namespace cx
