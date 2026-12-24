// SPDX-License-Identifier: Apache-2.0
#include "../src/cps_component_tree.hpp"

#include <cassert>
#include <utility>

using namespace cx::cps;

namespace {

Package fixture(const string& name, const Json& components, const Strings& defaults) {
    Json document = {
        {"cps_version", "0.15"}, {"name", name}, {"version", "1.0.0"},
        {"compat_version", "1.0.0"}, {"default_components", defaults},
        {"components", components}
    };
    auto parsed = parse_package(document, Path(name + ".cps"));
    assert(parsed.has_value());
    return std::move(*parsed);
}

Json interface_component(const Strings& requires = {}) {
    Json component = {{"type", "interface"}};
    if (!requires.empty()) component["requires"] = requires;
    return component;
}

void resolved_packages() {
    std::vector<Package> packages;
    packages.push_back(fixture("Math", Json{{"core", interface_component()}}, {"core"}));
    packages.push_back(fixture("App", Json{{"main", interface_component({"Math:core"})}}, {"main"}));
    auto graph = dependency_graph(packages, {"App:main"});
    assert(graph.has_value());
    auto tree = component_tree(packages, {"App:main"});
    assert(tree.has_value());
    assert(!tree->roots.empty());
    const auto json = component_tree_json(*tree);
    assert(json.at("roots").size() == tree->roots.size());
    assert(json == component_tree_json(*component_tree_from_graph(*graph)));
    auto again = component_tree(packages, {"App:main"});
    assert(again.has_value());
    assert(json == component_tree_json(*again));
    packages.clear();
    graph.reset();
    assert(json == component_tree_json(*tree));
}

void depth_and_repetition() {
    // A diamond and a back edge exercise the presentation of a resolved graph
    // independently of whether a resolver permits cyclic package requirements.
    Json graph = {
        {"nodes", Json::array({
            Json{{"id", "A:root"}, {"package", "A"}, {"component", "root"}},
            Json{{"id", "B:one"}, {"package", "B"}, {"component", "one"}},
            Json{{"id", "C:two"}, {"package", "C"}, {"component", "two"}},
            Json{{"id", "D:shared"}, {"package", "D"}, {"component", "shared"},
                 {"configuration", "Release"}}
        })},
        {"edges", Json::array({
            Json{{"from", "A:root"}, {"to", "C:two"}},
            Json{{"from", "A:root"}, {"to", "B:one"}},
            Json{{"from", "B:one"}, {"to", "D:shared"}},
            Json{{"from", "C:two"}, {"to", "D:shared"}},
            Json{{"from", "D:shared"}, {"to", "A:root"}},
            Json{{"from", "C:two"}, {"to", "Opt:lib"}, {"optional", true},
                 {"missing", true}, {"reason", "package unavailable"}}
        })},
        {"roots", Json::array({"A:root"})}
    };
    auto tree = component_tree_from_graph(graph);
    assert(tree.has_value());
    const auto& root = tree->roots.at(0);
    assert(root.children.size() == 2);
    assert(root.children.at(0).id == "B:one");
    const auto& shared = root.children.at(0).children.at(0);
    assert(shared.configuration == "Release");
    assert(shared.children.at(0).repeated && shared.children.at(0).cycle);
    const auto& other = root.children.at(1);
    assert(other.children.at(0).repeated && !other.children.at(0).cycle);
    const auto& missing = other.children.at(1);
    assert(missing.optional && missing.missing);
    assert(missing.reason == "package unavailable");
    ComponentTreeOptions limits;
    limits.max_depth = 1;
    auto shallow = component_tree_from_graph(graph, limits);
    assert(shallow.has_value());
    assert(shallow->roots.at(0).children.at(0).depth_limited);
    assert(shallow->roots.at(0).children.at(0).children.empty());
    limits.max_nodes = 2;
    auto limited = component_tree_from_graph(graph, limits);
    assert(!limited && limited.error().code == "cps-component-tree");
    limits.max_depth = 257;
    assert(!component_tree_from_graph(graph, limits));
    auto owned = component_tree_json(*tree);
    graph = Json::object();
    assert(owned == component_tree_json(*tree));
}

void errors_and_order() {
    Json graph = {
        {"nodes", Json{{"B", Json{{"id", "B"}}}, {"A", Json{{"id", "A"}}}}},
        {"edges", Json::array()}, {"roots", Json::array({"B", "A"})}
    };
    auto tree = component_tree_from_graph(graph);
    assert(tree.has_value());
    assert(tree->roots.at(0).id == "A");
    assert(tree->roots.at(1).id == "B");
    graph["roots"] = Json::array({"A", "B"});
    auto reordered = component_tree_from_graph(graph);
    assert(reordered.has_value());
    assert(component_tree_json(*tree) == component_tree_json(*reordered));
    graph["edges"] = Json::array({Json{{"from", "unknown"}, {"to", "A"}}});
    assert(!component_tree_from_graph(graph));
    assert(!component_tree_from_graph(Json::object()));
    std::vector<Package> packages;
    auto resolved = dependency_graph(packages, {"Absent:lib"});
    auto report = component_tree(packages, {"Absent:lib"});
    assert(!resolved && !report);
    assert(resolved.error().code == report.error().code);
    assert(resolved.error().message == report.error().message);
    assert(resolved.error().source == report.error().source);
}

} // namespace

int main() {
    resolved_packages();
    depth_and_repetition();
    errors_and_order();
}
