// SPDX-License-Identifier: Apache-2.0
#include "cps_native_module_requirements.hpp"

#include <cassert>

namespace {
using namespace cx::cps;
using namespace cx::cps::native_modules;

modules::Identity identity() {
    return {"x86_64-linux-gnu", "clang", "18", "libstdc++", "Debug"};
}

void portable_source_module_is_preserved_as_source_input() {
    Package package;
    package.name = "portable";
    SelectedComponent component;
    component.name = "core";
    component.attributes = Json::object({
        {"cpp_module_metadata", Json::object({
            {"path", "modules.json"},
            {"identity", Json::object({
                {"target", "x86_64-linux-gnu"}, {"compiler", "clang"},
                {"toolset", "18"}, {"crt", "libstdc++"},
                {"configuration", "Debug"}})}})}});
    const Path source = "portable.cppm";
    const std::vector<FileSetEntry> sets{{"includes", "portable.cppm", source}};
    const std::vector<DeclaredFile> files{{FileKind::source_module, source}};

    auto result = select(package, component, identity(), sets, files, string{"cxx20"});
    assert(result && result->has_value());
    assert(result->value().status == Status::supported);
    assert(result->value().compiler_inputs.size() == 1);
    assert(result->value().compiler_inputs[0].kind == FileKind::source_module);
    assert(result->value().compiler_inputs[0].path == source);
}

void mismatched_prebuilt_msvc_ifc_is_rejected() {
    Package package;
    package.name = "binary";
    SelectedComponent component;
    component.name = "core";
    component.attributes = Json::object({
        {"cpp_module_metadata", Json::object({
            {"path", "modules.json"},
            {"identity", Json::object({
                {"target", "x64-windows"}, {"compiler", "msvc"},
                {"toolset", "v143"}, {"crt", "MD"},
                {"configuration", "Release"}})}})}});
    modules::Identity caller{"x64-windows", "msvc", "v143", "MDd", "Debug"};
    const Path ifc = "core.ifc";
    const std::vector<FileSetEntry> sets{{"includes", "core.ifc", ifc}};
    const std::vector<DeclaredFile> files{{FileKind::prebuilt_bmi, ifc}};

    auto result = select(package, component, caller, sets, files, string{"msvc-ifc"});
    assert(!result);
    assert(result.error().code == "module_identity_mismatch");
}

void absent_abi_is_reported_without_compiler_receipt_inputs() {
    Package package;
    package.name = "portable";
    SelectedComponent component;
    component.name = "core";
    component.attributes = Json::object({
        {"cpp_module_metadata", Json::object({
            {"path", "modules.json"},
            {"identity", Json::object({
                {"target", "x86_64-linux-gnu"}, {"compiler", "clang"},
                {"toolset", "18"}, {"crt", "libstdc++"},
                {"configuration", "Debug"}})}})}});
    auto result = select(package, component, identity(), {}, {}, std::nullopt);
    assert(result && result->has_value());
    assert(result->value().status == Status::unsupported_abi);
    assert(result->value().compiler_inputs.empty());
}

} // namespace

// Source-only unit entry point. The repository's test harness can call this
// function from its existing test runner without requiring a new test framework.
void cps_native_module_requirements_unit_tests() {
    portable_source_module_is_preserved_as_source_input();
    mismatched_prebuilt_msvc_ifc_is_rejected();
    absent_abi_is_reported_without_compiler_receipt_inputs();
}
