// SPDX-License-Identifier: Apache-2.0
#include "cps_native_tool_exports.hpp"

#include <algorithm>
#include <cstdlib>
#include <iostream>
#include <string>
#include <vector>

namespace {

using cx::Json;
using cx::Path;
using cx::Strings;
namespace cps = cx::cps;

int failures = 0;

void check_impl(bool cond, const char* expr, int line) {
    if (!cond) {
        std::cerr << "FAILED at line " << line << ": " << expr << '\n';
        ++failures;
    }
}

#define CHECK(expr) check_impl(static_cast<bool>(expr), #expr, __LINE__)

bool contains_string(const Strings& list, const std::string& target) {
    return std::find(list.begin(), list.end(), target) != list.end();
}

Json make_host_and_target_artifact_report() {
    return {
        {"format", "cx-build-artifacts/1"},
        {"command", "build"},
        {"status", "produced"},
        {"ok", true},
        {"workspace", "/workspace/demo"},
        {"target", "linux-aarch64"},
        {"targetTriple", "aarch64-unknown-linux-gnu"},
        {"configuration", "release"},
        {"artifacts", {
            {
                {"node", "demo_lib"},
                {"component", "mylib"},
                {"package", "DemoPkg"},
                {"version", "1.2.0"},
                {"cpp", "23"},
                {"kind", "static"},
                {"path", "/workspace/demo/build/target/libdemolib.a"},
                {"configuration", "release"},
                {"role", "target"},
                {"target", "linux-aarch64"},
                {"targetTriple", "aarch64-unknown-linux-gnu"},
                {"sourceKind", "workspace"},
                {"sourceDirectory", "/workspace/demo/lib"},
                {"workspaceMember", "lib"},
                {"linkStatus", "linked"},
                {"state", "produced"}
            },
            {
                {"node", "demo_runtime_dep"},
                {"component", "runtime_dep"},
                {"package", "DemoPkg"},
                {"version", "1.2.0"},
                {"cpp", "23"},
                {"kind", "shared"},
                {"path", "/workspace/demo/build/target/libdemort.so"},
                {"configuration", "release"},
                {"role", "target"},
                {"target", "linux-aarch64"},
                {"targetTriple", "aarch64-unknown-linux-gnu"},
                {"sourceKind", "workspace"},
                {"sourceDirectory", "/workspace/demo/rt"},
                {"workspaceMember", "rt"},
                {"linkStatus", "linked"},
                {"state", "produced"}
            },
            {
                {"node", "demo_codegen"},
                {"component", "codegen"},
                {"package", "DemoPkg"},
                {"version", "1.2.0"},
                {"cpp", "23"},
                {"kind", "tool"},
                {"path", "/workspace/demo/build/host/bin/demo-codegen"},
                {"configuration", "release"},
                {"role", "host"},
                {"target", "linux-x86_64"},
                {"targetTriple", ""},
                {"sourceKind", "workspace"},
                {"sourceDirectory", "/workspace/demo/tools/codegen"},
                {"workspaceMember", "tools/codegen"},
                {"linkStatus", "linked"},
                {"state", "produced"}
            },
            {
                {"node", "internal_unselected_tool"},
                {"component", "internal_tool"},
                {"package", "DemoPkg"},
                {"version", "1.2.0"},
                {"cpp", "23"},
                {"kind", "executable"},
                {"path", "/workspace/demo/build/host/bin/internal-tool"},
                {"configuration", "release"},
                {"role", "host"},
                {"target", "linux-x86_64"},
                {"targetTriple", ""},
                {"sourceKind", "workspace"},
                {"sourceDirectory", "/workspace/demo/tools/internal"},
                {"workspaceMember", "tools/internal"},
                {"linkStatus", "linked"},
                {"state", "produced"}
            }
        }},
        {"graph", {
            {"nodes", {
                {
                    {"id", "demo_lib"},
                    {"kind", "static"},
                    {"role", "target"},
                    {"dependencies", {"demo_runtime_dep"}},
                    {"runtimeDependencies", {"demo_runtime_dep"}},
                    {"tools", {"demo_codegen", "internal_unselected_tool"}},
                    {"package", "DemoPkg"}
                },
                {
                    {"id", "demo_runtime_dep"},
                    {"kind", "shared"},
                    {"role", "target"},
                    {"dependencies", Json::array()},
                    {"runtimeDependencies", Json::array()},
                    {"tools", Json::array()},
                    {"package", "DemoPkg"}
                },
                {
                    {"id", "demo_codegen"},
                    {"kind", "tool"},
                    {"role", "host"},
                    {"dependencies", Json::array()},
                    {"runtimeDependencies", Json::array()},
                    {"tools", Json::array()},
                    {"package", "DemoPkg"}
                },
                {
                    {"id", "internal_unselected_tool"},
                    {"kind", "executable"},
                    {"role", "host"},
                    {"dependencies", Json::array()},
                    {"runtimeDependencies", Json::array()},
                    {"tools", Json::array()},
                    {"package", "DemoPkg"}
                }
            }},
            {"roots", {"demo_lib"}},
            {"edgeModel", "native-plan-deps"}
        }}
    };
}

void test_explicit_host_tool_validation_and_rejection() {
    const Json report = make_host_and_target_artifact_report();

    // Reject target-role node selected as a host tool.
    {
        cps::HostToolExportSpec bad_role;
        bad_role.node = "demo_lib";
        bad_role.package = "DemoPkg";
        bad_role.destination = Path("bin/demo_lib");
        const auto res = cps::select_host_tool_artifact(bad_role, report);
        CHECK(!res.has_value());
        CHECK(res.error().code == "non_host_tool_node" || res.error().code == "non_host_tool_artifact");
    }

    // Reject absolute or escaping destination paths (must be relocatable under @prefix@).
    {
        cps::HostToolExportSpec bad_abs;
        bad_abs.node = "demo_codegen";
        bad_abs.package = "DemoPkg";
        bad_abs.destination = Path("/usr/local/bin/demo-codegen");
        const auto res = cps::select_host_tool_artifact(bad_abs, report);
        CHECK(!res.has_value());
        CHECK(res.error().code == "invalid_destination");
    }
    {
        cps::HostToolExportSpec bad_escape;
        bad_escape.node = "demo_codegen";
        bad_escape.package = "DemoPkg";
        bad_escape.destination = Path("../outside/demo-codegen");
        const auto res = cps::select_host_tool_artifact(bad_escape, report);
        CHECK(!res.has_value());
        CHECK(res.error().code == "invalid_destination");
    }

    // Reject non-executable kind even if role is host.
    {
        Json tampered = report;
        tampered["artifacts"][2]["kind"] = "static";
        cps::HostToolExportSpec bad_kind;
        bad_kind.node = "demo_codegen";
        bad_kind.package = "DemoPkg";
        bad_kind.destination = Path("bin/demo-codegen");
        const auto res = cps::select_host_tool_artifact(bad_kind, tampered);
        CHECK(!res.has_value());
        CHECK(res.error().code == "non_executable_tool_artifact");
    }

    // Reject missing node.
    {
        cps::HostToolExportSpec missing;
        missing.node = "nonexistent_tool";
        missing.package = "DemoPkg";
        missing.destination = Path("bin/missing");
        const auto res = cps::select_host_tool_artifact(missing, report);
        CHECK(!res.has_value());
        CHECK(res.error().code == "missing_tool_artifact");
    }

    // Valid explicit host-tool selection succeeds with relocatable path.
    {
        cps::HostToolExportSpec valid_spec;
        valid_spec.node = "demo_codegen";
        valid_spec.package = "DemoPkg";
        valid_spec.component = "codegen";
        valid_spec.destination = Path("bin/demo-codegen");
        valid_spec.source_configuration = "release";
        valid_spec.configuration = "Release";
        const auto res = cps::select_host_tool_artifact(valid_spec, report);
        CHECK(res.has_value());
        CHECK(res->role == "host");
        CHECK(res->host_target == "linux-x86_64");
        CHECK(res->relocatable_path == "@prefix@/bin/demo-codegen");
        CHECK(res->observed_path == Path("/workspace/demo/build/host/bin/demo-codegen"));
    }
}

void test_host_target_separate_from_target_runtime_closure() {
    const Json report = make_host_and_target_artifact_report();

    const auto closure = cps::extract_target_runtime_closure(report, {"demo_lib"});
    CHECK(closure.has_value());
    CHECK(closure->target == "linux-aarch64");
    CHECK(closure->target_triple == "aarch64-unknown-linux-gnu");
    CHECK(contains_string(closure->runtime_nodes, "demo_lib"));
    CHECK(contains_string(closure->runtime_nodes, "demo_runtime_dep"));
    CHECK(!contains_string(closure->runtime_nodes, "demo_codegen"));
    CHECK(!contains_string(closure->runtime_nodes, "internal_unselected_tool"));
    CHECK(contains_string(closure->excluded_host_nodes, "demo_codegen"));
    CHECK(contains_string(closure->excluded_host_nodes, "internal_unselected_tool"));
    CHECK(closure->runtime_artifacts.size() == 1);
    CHECK(closure->runtime_artifacts.front() == Path("/workspace/demo/build/target/libdemort.so"));

    // Reject a host node passed as a target runtime closure root.
    const auto bad_closure = cps::extract_target_runtime_closure(report, {"demo_codegen"});
    CHECK(!bad_closure.has_value());
    CHECK(bad_closure.error().code == "host_node_in_target_closure");
}

void test_host_tool_plus_target_library_relocatable_and_resolver() {
    const Json report = make_host_and_target_artifact_report();
    const Path prefix_a = (std::filesystem::current_path() / "cx_test_install_a").lexically_normal();
    const Path prefix_b = (std::filesystem::current_path() / "cx_test_install_b").lexically_normal();

    // Base package layout export representing the target library component and
    // its target-only runtime closure.
    cps::PackageLayoutExport base_target_export;
    base_target_export.package = "DemoPkg";
    base_target_export.prefix = prefix_a;
    base_target_export.install_manifest = {
        {"format", "cx-cps-install-manifest/1"},
        {"package", "DemoPkg"}
    };
    base_target_export.documents.push_back(cps::PackageLayoutDocument{
        Path("lib/cps/DemoPkg/DemoPkg.cps"),
        {
            {"cps_version", "0.15.0"},
            {"name", "DemoPkg"},
            {"version", "1.2.0"},
            {"cps_path", "@prefix@/lib/cps/DemoPkg"},
            {"configurations", {"Release"}},
            {"default_components", {"mylib"}},
            {"platform", {{"isa", "aarch64"}, {"os", "linux"}}},
            {"components", {
                {"mylib", {
                    {"type", "archive"},
                    {"includes", {"@prefix@/include"}},
                    {"configurations", {
                        {"Release", {
                            {"location", "@prefix@/lib/libdemolib.a"},
                            {"runtime_files", {"@prefix@/lib/libdemort.so"}}
                        }}
                    }}
                }}
            }}
        },
        {}
    });

    cps::HostToolExportSpec tool_spec;
    tool_spec.node = "demo_codegen";
    tool_spec.package = "DemoPkg";
    tool_spec.component = "codegen";
    tool_spec.destination = Path("bin/demo-codegen");
    tool_spec.source_configuration = "release";
    tool_spec.configuration = "Release";
    tool_spec.attach_to_components = {"mylib"};
    tool_spec.host_platform = {{"isa", "x86_64"}, {"os", "linux"}};

    const auto exported = cps::export_native_tool_package(
        base_target_export, {tool_spec}, report, {"demo_lib"});
    CHECK(exported.has_value());
    CHECK(exported->tools.size() == 1);
    CHECK(exported->host_targets.size() == 1);
    CHECK(exported->host_targets[0]["target"] == "linux-x86_64");
    CHECK(exported->target_runtime_closure.target == "linux-aarch64");
    CHECK(!contains_string(exported->target_runtime_closure.runtime_nodes, "demo_codegen"));

    // Verify unselected internal tool is NOT exported into CPS components.
    const Json& master_doc = exported->layout_export.documents.front().document;
    const Json& components = master_doc["components"];
    CHECK(components.contains("codegen"));
    CHECK(components.contains("mylib"));
    CHECK(!components.contains("internal_tool"));
    CHECK(!components.contains("internal_unselected_tool"));

    // Verify all exported CPS paths are relocatable (@prefix@/...), never build paths.
    CHECK(components["codegen"]["configurations"]["Release"]["location"] == "@prefix@/bin/demo-codegen");
    CHECK(components["codegen"]["configurations"]["Release"]["tools"][0] == "@prefix@/bin/demo-codegen");
    CHECK(components["codegen"]["host"]["role"] == "host");
    CHECK(components["codegen"]["host"]["target"] == "linux-x86_64");
    CHECK(components["mylib"]["configurations"]["Release"]["tools"][0] == "@prefix@/bin/demo-codegen");
    CHECK(components["mylib"]["configurations"]["Release"]["runtime_files"].size() == 1);
    CHECK(components["mylib"]["configurations"]["Release"]["runtime_files"][0] == "@prefix@/lib/libdemort.so");

    // Verify ordinary package resolver selection at prefix_a.
    cps::ResolveOptions opts;
    opts.preferences = {"Release"};
    opts.target = {{"isa", "aarch64"}, {"os", "linux"}};

    const auto pkg_a = cps::load_exported_package(*exported);
    CHECK(pkg_a.has_value());
    if (pkg_a) {
        const auto selected_tool = cps::select_component(*pkg_a, "codegen", {"Release"});
        CHECK(selected_tool.has_value());
        const auto resolved_tool = cps::resolve({*pkg_a}, {"DemoPkg:codegen"}, opts);
        CHECK(resolved_tool.has_value());
        if (resolved_tool) {
            const string expected_tool_a = (prefix_a / "bin" / "demo-codegen").lexically_normal().generic_string();
            CHECK(contains_string(resolved_tool->usage.tools, expected_tool_a));
            CHECK(resolved_tool->usage.runtime_files.empty());
        }

        const auto resolved_lib = cps::resolve({*pkg_a}, {"DemoPkg:mylib"}, opts);
        CHECK(resolved_lib.has_value());
        if (resolved_lib) {
            const string expected_tool_a = (prefix_a / "bin" / "demo-codegen").lexically_normal().generic_string();
            const string expected_rt_a = (prefix_a / "lib" / "libdemort.so").lexically_normal().generic_string();
            CHECK(contains_string(resolved_lib->usage.tools, expected_tool_a));
            CHECK(contains_string(resolved_lib->usage.runtime_files, expected_rt_a));
            CHECK(!contains_string(resolved_lib->usage.runtime_files, expected_tool_a));
        }
    }

    // Relocate the exact same CPS documents to prefix_b and re-resolve without
    // modifying any document content.
    cps::NativeToolPackageExport relocated = *exported;
    relocated.prefix = prefix_b;
    relocated.layout_export.prefix = prefix_b;
    const auto resolved_b = cps::resolve_exported_package_tools(relocated, {"DemoPkg:codegen"}, opts);
    CHECK(resolved_b.has_value());
    if (resolved_b) {
        const string expected_tool_b = (prefix_b / "bin" / "demo-codegen").lexically_normal().generic_string();
        CHECK(contains_string(resolved_b->usage.tools, expected_tool_b));
    }

    // Exercise integrated NativePackageLayout + HostToolExportSpec export.
    cps::NativePackageLayout native_layout;
    native_layout.package = "DemoPkg";
    native_layout.version = "1.2.0";
    native_layout.prefix = prefix_a;
    native_layout.descriptor = Path("lib/cps/DemoPkg/DemoPkg.cps");
    native_layout.description = {
        {"cps_version", "0.15.0"},
        {"name", "DemoPkg"},
        {"version", "1.2.0"},
        {"default_components", {"mylib"}},
        {"platform", {{"isa", "aarch64"}, {"os", "linux"}}},
        {"components", {
            {"mylib", {
                {"type", "archive"},
                {"includes", {"@prefix@/include"}}
            }}
        }}
    };
    native_layout.configurations.push_back(cps::PackageConfigurationLayout{
        "release",
        "Release",
        {
            cps::PackageArtifactBinding{"demo_lib", Path("lib/libdemolib.a"), {}, {}}
        }
    });

    const auto integrated = cps::export_native_package_with_tools(native_layout, {tool_spec}, report);
    CHECK(integrated.has_value());
    if (integrated) {
        CHECK(integrated->tools.size() == 1);
        CHECK(contains_string(integrated->target_runtime_closure.excluded_host_nodes, "demo_codegen"));
    }
}

void test_workspace_batch_and_installation_attach() {
    const Json report = make_host_and_target_artifact_report();
    const Path prefix = (std::filesystem::current_path() / "cx_test_workspace_install").lexically_normal();

    cps::HostToolExportSpec tool_spec;
    tool_spec.node = "demo_codegen";
    tool_spec.package = "DemoTools";
    tool_spec.component = "codegen";
    tool_spec.destination = Path("bin/demo-codegen");
    tool_spec.configuration = "Release";

    const auto batch = cps::export_workspace_tool_exports({}, {tool_spec}, report);
    CHECK(batch.has_value());
    if (batch) {
        CHECK(batch->size() == 1);
        CHECK(batch->front().package == "DemoTools");
        CHECK(batch->front().tools.front().relocatable_path == "@prefix@/bin/demo-codegen");
    }

    const Json workspace_install = {
        {"format", "cx-workspace-export/1"},
        {"packages", {
            {"DemoTools", {
                {"cps_version", "0.15.0"},
                {"name", "DemoTools"},
                {"components", Json::object()}
            }}
        }}
    };
    const auto attached = cps::attach_workspace_tool_exports(workspace_install, {tool_spec}, report, prefix);
    CHECK(attached.has_value());
    if (attached) {
        CHECK((*attached)["toolExports"].size() == 1);
        CHECK((*attached)["hostTargets"][0]["target"] == "linux-x86_64");
        CHECK((*attached)["targetRuntimeClosure"]["target"] == "linux-aarch64");
        CHECK((*attached)["packages"]["DemoTools"]["components"]["codegen"]["location"] == "@prefix@/bin/demo-codegen");
    }
}

} // namespace

int main() {
    test_explicit_host_tool_validation_and_rejection();
    test_host_target_separate_from_target_runtime_closure();
    test_host_tool_plus_target_library_relocatable_and_resolver();
    test_workspace_batch_and_installation_attach();
    if (failures != 0) {
        std::cerr << failures << " test check(s) failed.\n";
        return 1;
    }
    return 0;
}
