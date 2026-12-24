#include "native_components.hpp"

#include <algorithm>
#include <functional>
#include <set>
#include <string>
#include <unordered_map>
#include <utility>
#include <vector>

namespace cx {
namespace {

struct Component {
    string id;
    Strings dependencies;
    string kind;
    Strings artifacts;
    bool runtime = false;
    bool maintainer = false;
};

string required_string(const Json &value, const string &field, const string &context) {
    if (!value.is_string())
        fail("native-component-invalid", context + " must be a string");
    string result = value.get<string>();
    if (result.empty())
        fail("native-component-invalid", context + " must not be empty");
    return result;
}

Strings string_array(const Json &value, const string &field, const string &context) {
    if (!value.is_array())
        fail("native-component-invalid", context + " must be an array");
    Strings result;
    std::set<string> seen;
    for (const auto &item : value) {
        string s = required_string(item, field, context + " item");
        if (!seen.insert(s).second)
            fail("native-component-invalid", context + " contains duplicate '" + s + "'");
        result.push_back(std::move(s));
    }
    return result;
}

} // namespace

Json native_component_graph(Json input) {
    if (!input.is_object() || !input.contains("components") || !input["components"].is_object())
        fail("native-component-invalid", "components must be an object");
    if (!input.contains("selected") || !input["selected"].is_array())
        fail("native-component-invalid", "selected must be an array");

    const bool include_maintainer = input.value("includeMaintainer", false);
    std::map<string, Component> components;
    for (auto it = input["components"].begin(); it != input["components"].end(); ++it) {
        const string id = it.key();
        const Json &raw = it.value();
        if (id.empty() || !raw.is_object())
            fail("native-component-invalid", "each component must have a nonempty id and object definition");
        Component c;
        c.id = id;
        if (!raw.contains("dependencies")) c.dependencies = {};
        else c.dependencies = string_array(raw["dependencies"], "dependencies", id + ".dependencies");
        c.kind = raw.contains("kind") ? required_string(raw["kind"], "kind", id + ".kind") : "library";
        if (raw.contains("artifacts")) c.artifacts = string_array(raw["artifacts"], "artifacts", id + ".artifacts");
        if (raw.contains("runtime") && !raw["runtime"].is_boolean())
            fail("native-component-invalid", id + ".runtime must be boolean");
        if (raw.contains("maintainer") && !raw["maintainer"].is_boolean())
            fail("native-component-invalid", id + ".maintainer must be boolean");
        c.runtime = raw.value("runtime", false);
        c.maintainer = raw.value("maintainer", false);
        components.emplace(id, std::move(c));
    }

    Strings selected = string_array(input["selected"], "selected", "selected");
    std::set<string> roots(selected.begin(), selected.end());
    for (const auto &id : selected)
        if (!components.count(id)) fail("native-component-missing", "selected component '" + id + "' does not exist");

    std::map<string, int> state;
    Strings order, stack;
    std::function<void(const string &)> visit = [&](const string &id) {
        const auto found = components.find(id);
        if (found == components.end()) fail("native-component-missing", "dependency target '" + id + "' does not exist");
        if (!include_maintainer && found->second.maintainer && !roots.count(id)) return;
        if (state[id] == 2) return;
        if (state[id] == 1) {
            string cycle;
            for (const auto &part : stack) cycle += (cycle.empty() ? "" : " -> ") + part;
            fail("native-component-cycle", "dependency cycle: " + cycle + " -> " + id);
        }
        state[id] = 1;
        stack.push_back(id);
        for (const auto &dep : found->second.dependencies) visit(dep);
        stack.pop_back();
        state[id] = 2;
        order.push_back(id);
    };
    for (const auto &id : selected) visit(id);

    std::map<string, string> artifact_owner;
    for (const auto &id : order) {
        for (const auto &artifact : components.at(id).artifacts) {
            auto [it, inserted] = artifact_owner.emplace(artifact, id);
            if (!inserted && it->second != id)
                fail("native-component-collision", "artifact '" + artifact + "' is produced by both '" + it->second + "' and '" + id + "'");
        }
    }
    Json ordered = Json::array(), build = Json::array(), link = Json::array(), install = Json::array();
    for (const auto &id : order) {
        const auto &c = components.at(id);
        ordered.push_back(id);
        build.push_back(id);
        if (c.kind == "static" || c.kind == "library" || c.kind == "shared") link.push_back(id);
        if (c.runtime) install.push_back(id);
    }
    return Json{{"selected", selected}, {"order", ordered}, {"build", build},
                {"link", link}, {"install", install}};
}
} // namespace cx
