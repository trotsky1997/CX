// SPDX-License-Identifier: Apache-2.0
#include "../src/cps_native_component_runtime.hpp"
#include <cassert>

using namespace cx;
using namespace cx::cps;

namespace {

struct Fixture {
    Path root = fs::absolute(Path("cps-runtime-fixture")).lexically_normal();
    RuntimePlanOptions options;
    RuntimePlan candidate;
    NativeComponentRuntimeGraph graph;
    Json report;

    Fixture() {
        options.destination_directory = root / "bin";
        options.configuration = "release";
        options.target = {{"id", "windows-x64"}};
        options.windows = true;
        candidate.configuration = options.configuration;
        candidate.target = options.target;
        graph.configuration = options.configuration;
        graph.target = "windows-x64";
        graph.roots = {"app"};
        graph.nodes = {
            {"app", NativeComponentRole::static_, {"api", "codegen"}, {}, {}},
            {"api", NativeComponentRole::interface_, {"front"}, {}, {}},
            {"front", NativeComponentRole::shared, {"back"}, root / "lib" / "front.dll", root / "lib" / "front.lib"},
            {"back", NativeComponentRole::shared, {}, root / "lib" / "back.dll", root / "lib" / "back.lib"},
            {"codegen", NativeComponentRole::tool, {"hostlib"}, {}, {}},
            {"hostlib", NativeComponentRole::shared, {}, root / "host" / "host.dll", {}},
            {"unused", NativeComponentRole::shared, {}, root / "other" / "unused.dll", {}}
        };
        report = {{"format", "cx-build-artifacts/1"}, {"status", "produced"}, {"ok", true},
                  {"configuration", "release"}, {"target", "windows-x64"},
                  {"artifacts", Json::array()}};
        for (const auto& node : graph.nodes) {
            if (node.role == NativeComponentRole::interface_ || node.role == NativeComponentRole::tool ||
                node.id == "hostlib" || node.id == "unused") continue;
            report["artifacts"].push_back({{"node", node.id},
                {"kind", node.role == NativeComponentRole::static_ ? "static" : "shared"},
                {"configuration", "release"}, {"target", "windows-x64"}, {"role", "target"},
                {"path", u8(root / "build" / (node.id + ".lib"))}, {"linkStatus", "linked"}});
        }
        for (const auto& source : {root / "lib" / "front.dll", root / "lib" / "back.dll",
                                   root / "other" / "unused.dll"})
            candidate.files.push_back({source, options.destination_directory / source.filename()});
    }

    NativeComponentRuntimeResult plan() const {
        return native_component_runtime_plan(graph, report, candidate, options);
    }
};

void transitive_runtime_excludes_link_and_host_products() {
    Fixture f;
    auto result = f.plan();
    assert(result);
    const auto& plan = *result.plan;
    assert(plan.configuration == "release");
    assert(plan.target == f.options.target);
    assert(plan.files.size() == 2);
    assert(plan.files[0].source == f.root / "lib" / "back.dll");
    assert(plan.files[1].source == f.root / "lib" / "front.dll");
    assert(plan.files[0].destination == f.options.destination_directory / "back.dll");
    assert(plan.search_directories.size() == 1);
}

void missing_transitive_runtime_fails() {
    Fixture f;
    f.candidate.files.erase(f.candidate.files.begin() + 1);
    assert(!f.plan());
}

void configuration_and_target_are_checked() {
    Fixture f;
    f.report["configuration"] = "dev";
    assert(!f.plan());
    f.report["configuration"] = "release";
    f.candidate.target = {{"id", "other"}};
    assert(!f.plan());
}

void import_library_is_rejected_as_runtime() {
    Fixture f;
    f.graph.nodes[2].installed_runtime = f.root / "lib" / "front.lib";
    assert(!f.plan());
}

void unknown_dependency_fails() {
    Fixture f;
    f.graph.nodes[1].dependencies.push_back("missing");
    assert(!f.plan());
}

void cycles_and_shared_dependencies_are_deduplicated() {
    Fixture f;
    f.graph.nodes[3].dependencies = {"api"};
    f.graph.nodes[0].dependencies.push_back("back");
    auto result = f.plan();
    assert(result && result.plan->files.size() == 2);
}

void invalid_destination_fails() {
    Fixture f;
    f.candidate.files[0].destination = f.root / "outside" / "front.dll";
    assert(!f.plan());
}

void artifact_path_and_role_are_checked() {
    Fixture f;
    assert(f.plan());
    f.report["artifacts"][1]["path"] = "build/front.dll";
    assert(!f.plan());
    f.report["artifacts"][1]["path"] = u8(f.root / "build" / "front.dll");
    assert(f.plan());
    f.report["artifacts"][1]["role"] = "host";
    assert(!f.plan());
    f.report["artifacts"][1]["role"] = "target";
    f.report["artifacts"][1]["path"] = u8(f.root / "build" / "");
    assert(!f.plan());
}

void runtime_destination_collision_is_rejected() {
    Fixture f;
    auto duplicate = f.candidate.files[0];
    f.candidate.files.push_back(duplicate);
    assert(!f.plan()); // ambiguous source mapping must not be chosen
    f.candidate.files.pop_back();
    f.graph.nodes[3].installed_runtime = f.root / "another" / "FRONT.dll";
    f.candidate.files[1] = {f.graph.nodes[3].installed_runtime,
                           f.options.destination_directory / "FRONT.dll"};
    assert(!f.plan()); // Windows basename collision despite different sources
}

void interface_only_has_empty_runtime() {
    Fixture f;
    f.graph.roots = {"api"};
    f.graph.nodes[1].dependencies.clear();
    auto result = f.plan();
    assert(result && result.plan->files.empty());
}

} // namespace

int main() {
    transitive_runtime_excludes_link_and_host_products();
    missing_transitive_runtime_fails();
    configuration_and_target_are_checked();
    import_library_is_rejected_as_runtime();
    unknown_dependency_fails();
    cycles_and_shared_dependencies_are_deduplicated();
    invalid_destination_fails();
    artifact_path_and_role_are_checked();
    runtime_destination_collision_is_rejected();
    interface_only_has_empty_runtime();
}
