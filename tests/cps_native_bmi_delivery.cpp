// SPDX-License-Identifier: Apache-2.0
#include "cps_native_bmi_delivery.hpp"
#include "cps_install_package_layout.hpp"

#include <iostream>
#include <string>
#include <vector>

namespace {

using namespace cx::cps;
using namespace cx::cps::bmi_delivery;
using cx::Json;
using cx::Path;
using cx::string;
using cx::cps::native_modules::FileKind;

int failures = 0;

void expect(bool cond, const string& message) {
    if (!cond) {
        ++failures;
        std::cerr << "FAIL: " << message << "\n";
    }
}

ModuleCompilerIdentity make_msvc_identity() {
    ModuleCompilerIdentity id;
    id.compiler = "msvc";
    id.target = "x86_64-pc-windows-msvc";
    id.abi = "msvc-ifc-v1-x64-std20-md";
    id.cpp_standard = "c++20";
    id.stdlib = "msvc-stl";
    id.bmi_format = "ifc";
    return id;
}

ModuleCompilerIdentity make_clang_identity() {
    ModuleCompilerIdentity id;
    id.compiler = "clang";
    id.compiler_version = "18.1.8";
    id.target = "x86_64-pc-linux-gnu";
    id.abi = "itanium-cxx20-clang18-libcxx";
    id.cpp_standard = "c++20";
    id.stdlib = "libc++";
    id.bmi_format = "pcm";
    return id;
}

Json make_msvc_artifact_report() {
    Json report = Json::object();
    report["artifacts"] = Json::array({
        Json{
            {"node", "math.core:static:dev"},
            {"kind", "static"},
            {"role", "primary"},
            {"configuration", "dev"},
            {"target", "math_core"},
            {"path", "build/dev/math_core.lib"}
        },
        Json{
            {"node", "math.core:ifc:dev"},
            {"kind", "prebuilt_bmi"},
            {"role", "ifc"},
            {"configuration", "dev"},
            {"target", "math_core"},
            {"module_name", "math.core"},
            {"path", "build/dev/ifc/math.core.ifc"},
            {"identity", Json{
                {"compiler", "msvc"},
                {"compiler_version", "19.41.34120"},
                {"target", "x86_64-pc-windows-msvc"},
                {"abi", "msvc-ifc-v1-x64-std20-md"},
                {"cpp_standard", "c++20"},
                {"stdlib", "msvc-stl"},
                {"bmi_format", "ifc"},
                {"toolset", "v143"},
                {"runtime", "MultiThreadedDLL"}
            }}
        },
        Json{
            {"node", "math.vec:ifc:dev"},
            {"kind", "prebuilt_bmi"},
            {"role", "ifc"},
            {"configuration", "dev"},
            {"target", "math_vec"},
            {"module_name", "math.vec"},
            {"path", "build/dev/ifc/math.vec.ifc"},
            {"identity", Json{
                {"compiler", "msvc"},
                {"compiler_version", "19.41.34120"},
                {"target", "x86_64-pc-windows-msvc"},
                {"abi", "msvc-ifc-v1-x64-std20-md"},
                {"cpp_standard", "c++20"},
                {"stdlib", "msvc-stl"},
                {"bmi_format", "ifc"},
                {"toolset", "v143"},
                {"runtime", "MultiThreadedDLL"}
            }}
        }
    });
    return report;
}

void test_msvc_ifc_delivery() {
    PackageConfigurationLayout layout;
    layout.source_configuration = "dev";
    layout.configuration = "Debug";
    layout.artifacts = {
        PackageArtifactBinding{"math.core:ifc:dev",
                               Path("lib\\cps\\math\\bmi\\Debug\\math.core.ifc")},
        PackageArtifactBinding{"math.vec:ifc:dev",
                               Path("lib/cps/math/bmi/Debug/math.vec.ifc")}
    };

    DeclaredModuleSpec core_spec;
    core_spec.component = "core";
    core_spec.node = "math.core:ifc:dev";
    core_spec.module_name = "math.core";
    core_spec.kind = FileKind::prebuilt_bmi;
    core_spec.identity = make_msvc_identity();
    core_spec.requirements.compile_features = {"cxx_std_20"};
    core_spec.requirements.compile_definitions = {"MATH_CORE_EXPORT=1"};

    DeclaredModuleSpec vec_spec;
    vec_spec.component = "vec";
    vec_spec.node = "math.vec:ifc:dev";
    vec_spec.module_name = "math.vec";
    vec_spec.kind = FileKind::prebuilt_bmi;
    vec_spec.identity = make_msvc_identity();
    vec_spec.requirements.imported_modules = {"math.core"};
    vec_spec.requirements.compile_features = {"cxx_std_20"};

    auto bound = bind_module_layout(layout, {core_spec, vec_spec});
    expect(bound.has_value(), "bind_module_layout should succeed for MSVC layout");
    if (!bound) return;

    ModuleDeliveryRequest req;
    req.package = "math";
    req.version = "1.2.0";
    req.modules = *bound;
    req.base_components = Json{
        {"core", Json{
            {"type", "archive"},
            {"configurations", Json{
                {"Debug", Json{
                    {"location", "@prefix@/lib/math_core.lib"}
                }}
            }}
        }}
    };

    auto delivered = deliver_native_modules(req, make_msvc_artifact_report());
    expect(delivered.has_value(), "MSVC IFC delivery should succeed");
    if (!delivered) return;

    expect(delivered->install_mappings.size() == 2,
           "expected two MSVC IFC install mappings");
    expect(delivered->install_mappings[0].destination.generic_string() ==
               "lib/cps/math/bmi/Debug/math.core.ifc",
           "Windows separators must normalize to relocatable forward slashes");
    expect(delivered->install_mappings[0].cps_location ==
               "@prefix@/lib/cps/math/bmi/Debug/math.core.ifc",
           "cps_location must retain @prefix@-relative relocatable destination");
    expect(delivered->install_mappings[0].identity.compiler_version == "19.41.34120",
           "observed compiler_version must be retained");
    expect(delivered->install_mappings[0].identity.extra.contains("toolset") &&
               delivered->install_mappings[0].identity.extra["toolset"] == "v143",
           "observed MSVC toolset extra identity must be retained");
    expect(delivered->install_mappings[0].source_configuration == "dev" &&
               delivered->install_mappings[0].configuration == "Debug",
           "source and public CPS configuration labels must both be retained");

    expect(delivered->file_sets.is_array() && delivered->file_sets.size() == 2,
           "expected two CPS module file_sets (core and vec)");
    expect(delivered->components["core"]["type"] == "archive",
           "existing base_components type must be preserved");
    expect(delivered->components["core"]["configurations"]["Debug"]["location"] ==
               "@prefix@/lib/math_core.lib",
           "existing base_components location must be preserved");
    expect(delivered->components["vec"]["configurations"]["Debug"]["modules"][0]["requires"][0] ==
               "math.core",
           "vec module must retain explicit math.core module requirement");
    expect(delivered->cps_package["cps_version"] == "0.15",
           "cps_package must emit CPS 0.15 version");

    auto declared = declared_module_files(*delivered, "vec", "Debug");
    expect(declared.has_value() && declared->size() == 1 &&
               declared->front().kind == FileKind::prebuilt_bmi &&
               declared->front().path == Path("lib/cps/math/bmi/Debug/math.vec.ifc"),
           "declared_module_files must return explicit prebuilt_bmi entry");

    auto usage = module_component_usage(*delivered, "core", "Debug");
    expect(usage.has_value() && usage->module_metadata.size() == 1 &&
               usage->module_metadata[0] ==
                   "@prefix@/lib/cps/math/bmi/Debug/math.core.ifc" &&
               usage->definitions.size() == 1 &&
               usage->definitions[0] == "MATH_CORE_EXPORT=1",
           "module_component_usage must expose module_metadata and compile definitions");
}

void test_native_module_source_and_bmi_delivery() {
    Json report = Json::array({
        Json{
            {"node", "net.core:ixx:Release"},
            {"role", "module_interface"},
            {"configuration", "Release"},
            {"module_name", "net.core"},
            {"path", "src/net/core.cppm"}
        },
        Json{
            {"node", "net.core:pcm:Release"},
            {"role", "module_bmi"},
            {"configuration", "Release"},
            {"module_name", "net.core"},
            {"path", "build/release/net.core.bmi_blob"},
            {"identity", Json{
                {"compiler", "clang"},
                {"compiler_version", "18.1.8"},
                {"target", "x86_64-pc-linux-gnu"},
                {"abi", "itanium-cxx20-clang18-libcxx"},
                {"cpp_standard", "c++20"},
                {"stdlib", "libc++"},
                {"bmi_format", "pcm"}
            }}
        },
        Json{
            {"node", "net.http:pcm:Release"},
            {"role", "module_bmi"},
            {"configuration", "Release"},
            {"module_name", "net.http"},
            {"path", "build/release/net.http.bmi_blob"},
            {"identity", Json{
                {"compiler", "clang"},
                {"compiler_version", "18.1.8"},
                {"target", "x86_64-pc-linux-gnu"},
                {"abi", "itanium-cxx20-clang18-libcxx"},
                {"cpp_standard", "c++20"},
                {"stdlib", "libc++"},
                {"bmi_format", "pcm"}
            }}
        }
    });

    DeclaredModuleMapping src_map;
    src_map.component = "net";
    src_map.configuration = "Release";
    src_map.source_configuration = "Release";
    src_map.node = "net.core:ixx:Release";
    src_map.module_name = "net.core";
    src_map.kind = FileKind::source_module;
    src_map.destination = Path("include/net/modules/core.cppm");
    src_map.identity = make_clang_identity();
    src_map.identity.bmi_format.clear();
    src_map.requirements.includes = {"@prefix@/include"};

    DeclaredModuleMapping bmi_core;
    bmi_core.component = "net";
    bmi_core.configuration = "Release";
    bmi_core.source_configuration = "Release";
    bmi_core.node = "net.core:pcm:Release";
    bmi_core.module_name = "net.core";
    bmi_core.kind = FileKind::prebuilt_bmi;
    bmi_core.destination = Path("lib/cps/net/bmi/Release/net.core.bmi_blob");
    bmi_core.identity = make_clang_identity();

    DeclaredModuleMapping bmi_http;
    bmi_http.component = "net";
    bmi_http.configuration = "Release";
    bmi_http.source_configuration = "Release";
    bmi_http.node = "net.http:pcm:Release";
    bmi_http.module_name = "net.http";
    bmi_http.kind = FileKind::prebuilt_bmi;
    bmi_http.destination = Path("lib/cps/net/bmi/Release/net.http.bmi_blob");
    bmi_http.identity = make_clang_identity();
    bmi_http.requirements.imported_modules = {"net.core"};

    ModuleDeliveryRequest req;
    req.package = "net";
    req.version = "2.0.0";
    req.modules = {src_map, bmi_core, bmi_http};

    auto delivered = deliver_native_modules(req, report);
    expect(delivered.has_value(),
           "native source_module + prebuilt_bmi delivery should succeed");
    if (!delivered) return;

    expect(delivered->file_sets.size() == 2,
           "source_module and prebuilt_bmi must form two distinct file_sets, grouping core+http BMIs");
    expect(delivered->file_sets[0]["kind"] == "source_module",
           "first file_set must retain source_module kind");
    expect(delivered->file_sets[1]["kind"] == "prebuilt_bmi" &&
               delivered->file_sets[1]["files"].size() == 2,
           "second file_set must group both prebuilt_bmi modules with shared identity");
    expect(delivered->install_manifest["artifacts"].size() == 3,
           "install_manifest must contain all three observed->destination mappings");
}

void test_reject_missing_and_mismatched_artifacts() {
    auto report = make_msvc_artifact_report();

    auto base_mapping = []() {
        DeclaredModuleMapping m;
        m.component = "core";
        m.configuration = "Debug";
        m.source_configuration = "dev";
        m.node = "math.core:ifc:dev";
        m.module_name = "math.core";
        m.kind = FileKind::prebuilt_bmi;
        m.destination = Path("lib/cps/math/bmi/Debug/math.core.ifc");
        m.identity = make_msvc_identity();
        return m;
    };

    // Missing observed node
    {
        ModuleDeliveryRequest req;
        req.package = "math";
        auto m = base_mapping();
        m.node = "math.missing:ifc:dev";
        req.modules = {m};
        auto res = deliver_native_modules(req, report);
        expect(!res.has_value() && res.error().code == "missing_observed_module",
               "missing node must be rejected as missing_observed_module");
    }

    // Observed artifact flagged present=false
    {
        ModuleDeliveryRequest req;
        req.package = "math";
        req.modules = {base_mapping()};
        Json unbuilt = report;
        unbuilt["artifacts"][1]["present"] = false;
        auto res = deliver_native_modules(req, unbuilt);
        expect(!res.has_value() && res.error().code == "missing_observed_file",
               "unbuilt observed module file must be rejected");
    }

    // On-disk verification enabled for non-existent path
    {
        ModuleDeliveryRequest req;
        req.package = "math";
        req.verify_observed_files_exist = true;
        req.modules = {base_mapping()};
        auto res = deliver_native_modules(req, report);
        expect(!res.has_value() && res.error().code == "missing_observed_file",
               "verify_observed_files_exist must reject missing on-disk module file");
    }

    // Configuration mismatch
    {
        ModuleDeliveryRequest req;
        req.package = "math";
        auto m = base_mapping();
        m.source_configuration = "rel";
        req.modules = {m};
        auto res = deliver_native_modules(req, report);
        expect(!res.has_value() && res.error().code == "configuration_mismatch",
               "source_configuration mismatch must be rejected");
    }

    // Module name mismatch
    {
        ModuleDeliveryRequest req;
        req.package = "math";
        auto m = base_mapping();
        m.module_name = "math.other";
        req.modules = {m};
        auto res = deliver_native_modules(req, report);
        expect(!res.has_value() && res.error().code == "module_name_mismatch",
               "module name mismatch must be rejected");
    }

    // Kind mismatch (no suffix inference fallback)
    {
        ModuleDeliveryRequest req;
        req.package = "math";
        auto m = base_mapping();
        m.kind = FileKind::source_module;
        req.modules = {m};
        auto res = deliver_native_modules(req, report);
        expect(!res.has_value() && res.error().code == "kind_mismatch",
               "FileKind mismatch must be rejected");
    }

    // ABI mismatch
    {
        ModuleDeliveryRequest req;
        req.package = "math";
        auto m = base_mapping();
        m.identity.abi = "msvc-ifc-v2-different";
        req.modules = {m};
        auto res = deliver_native_modules(req, report);
        expect(!res.has_value() && res.error().code == "abi_mismatch",
               "ABI mismatch must be rejected");
    }

    // Compiler/extra identity mismatch
    {
        ModuleDeliveryRequest req;
        req.package = "math";
        auto m = base_mapping();
        m.identity.extra["toolset"] = "v142";
        req.modules = {m};
        auto res = deliver_native_modules(req, report);
        expect(!res.has_value() && res.error().code == "identity_mismatch",
               "MSVC toolset mismatch must be rejected");
    }
}

void test_reject_non_relocatable_and_invalid_declarations() {
    auto report = make_msvc_artifact_report();

    auto base_mapping = []() {
        DeclaredModuleMapping m;
        m.component = "core";
        m.configuration = "Debug";
        m.source_configuration = "dev";
        m.node = "math.core:ifc:dev";
        m.module_name = "math.core";
        m.kind = FileKind::prebuilt_bmi;
        m.destination = Path("lib/cps/math/bmi/Debug/math.core.ifc");
        m.identity = make_msvc_identity();
        return m;
    };

    for (const string& bad : {string("/abs/math.core.ifc"),
                              string("C:\\abs\\math.core.ifc"),
                              string("../escape/math.core.ifc"),
                              string("@prefix@/lib/math.core.ifc")}) {
        ModuleDeliveryRequest req;
        req.package = "math";
        auto m = base_mapping();
        m.destination = Path(bad);
        req.modules = {m};
        auto res = deliver_native_modules(req, report);
        expect(!res.has_value() && res.error().code == "non_relocatable_destination",
               "non-relocatable destination '" + bad + "' must be rejected");
    }

    // Missing explicit ABI
    {
        ModuleDeliveryRequest req;
        req.package = "math";
        auto m = base_mapping();
        m.identity.abi.clear();
        req.modules = {m};
        auto res = deliver_native_modules(req, report);
        expect(!res.has_value() && res.error().code == "missing_abi_identity",
               "missing explicit ABI must be rejected without inference");
    }

    // Duplicate destination
    {
        ModuleDeliveryRequest req;
        req.package = "math";
        auto m1 = base_mapping();
        auto m2 = base_mapping();
        m2.node = "math.vec:ifc:dev";
        m2.module_name = "math.vec";
        req.modules = {m1, m2};
        auto res = deliver_native_modules(req, report);
        expect(!res.has_value() && res.error().code == "duplicate_destination",
               "duplicate destination must be rejected");
    }

    // Self-import cycle
    {
        ModuleDeliveryRequest req;
        req.package = "math";
        auto m = base_mapping();
        m.requirements.imported_modules = {"math.core"};
        req.modules = {m};
        auto res = deliver_native_modules(req, report);
        expect(!res.has_value() && res.error().code == "invalid_module_requirement",
               "self-importing module requirement must be rejected");
    }

    // Unclassified module record in raw report (no kind, no unambiguous role)
    {
        Json ambiguous_report = Json::array({
            Json{
                {"node", "math.core:ifc:dev"},
                {"configuration", "dev"},
                {"module_name", "math.core"},
                {"path", "build/dev/ifc/math.core.ifc"}
            }
        });
        auto parsed = parse_observed_module_artifacts(ambiguous_report);
        expect(!parsed.has_value() && parsed.error().code == "missing_module_kind",
               "module record without explicit kind/role must be rejected instead of suffix-inferred");
    }
}

} // namespace

int main() {
    test_msvc_ifc_delivery();
    test_native_module_source_and_bmi_delivery();
    test_reject_missing_and_mismatched_artifacts();
    test_reject_non_relocatable_and_invalid_declarations();

    if (failures != 0) {
        std::cerr << failures << " test assertion(s) failed\n";
        return 1;
    }
    return 0;
}
