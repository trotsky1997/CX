// SPDX-License-Identifier: Apache-2.0
#include "../src/cps_native_component_dependency_usage.hpp"

#include <cassert>

using namespace cx;

// Source-only test entry point. The host test runner may call this function.
void test_cps_native_component_dependency_usage() {
    using namespace cx::cps;

    Json packages = Json::object();
    packages["alpha"]["components"]["core"] = {
        {"includes", {"include", "include/detail"}},
        {"definitions", {"ALPHA=1"}},
        {"compile_flags", {"-fexample"}},
        {"link_libraries", {"one", "two", "one"}},
        {"link_flags", {"flag"}},
        {"location", "lib/core.a"}
    };
    packages["beta"]["components"]["core"] = {
        {"definitions", {"BETA"}}, {"link_location", "lib/beta.lib"}
    };

    ComponentTreeNode root;
    root.id = "alpha:core";
    root.package = "alpha";
    root.component = "core";
    root.configuration = "Release";
    ComponentTreeNode beta;
    beta.id = "beta:core";
    beta.package = "beta";
    beta.component = "core";
    ComponentTreeNode cycle = root;
    cycle.repeated = true;
    cycle.cycle = true;
    beta.children.push_back(cycle);
    ComponentTreeNode missing;
    missing.id = "absent:extra";
    missing.package = "absent";
    missing.component = "extra";
    missing.optional = true;
    missing.missing = true;
    missing.reason = "not found";
    root.children.push_back(beta);
    root.children.push_back(missing);
    ComponentTree tree;
    tree.roots.push_back(root);
    tree.roots.push_back(beta);

    const auto report = native_component_dependency_usage(tree, packages);
    assert(report.roots.size() == 2);
    assert(report.roots[0] == 0 && report.roots[1] == 4);
    assert(report.entries.size() == 6);
    assert(!report.entries[0].parent);
    assert(report.entries[0].children.size() == 2);
    assert(report.entries[0].children[0] == 1 && report.entries[0].children[1] == 3);
    assert(report.entries[1].package == "beta");
    assert(report.entries[1].parent && *report.entries[1].parent == 0);
    assert(report.entries[2].cycle && report.entries[2].repeated);
    assert(report.entries[2].children.empty());
    assert(report.entries[3].optional && report.entries[3].missing);
    assert(report.entries[3].reason == "not found");
    assert(!report.entries[3].public_component);
    assert(report.entries[3].compile.empty());
    assert(report.entries[0].configuration == "Release");
    assert(report.entries[0].link["link_libraries"] == packages["alpha"]["components"]["core"]["link_libraries"]);
    assert(report.entries[1].compile["definitions"] == packages["beta"]["components"]["core"]["definitions"]);
    const auto json = native_component_dependency_usage_json(report);
    assert(json["entries"][3]["public_component"].is_null());
    assert(json["entries"][2]["cycle"] == true);
    assert(json["entries"][0]["parent"].is_null());

    const auto empty = native_component_dependency_usage(ComponentTree{}, Json::object());
    assert(empty.entries.empty() && empty.roots.empty());
}

int main() { test_cps_native_component_dependency_usage(); }
