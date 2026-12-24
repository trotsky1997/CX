// SPDX-License-Identifier: Apache-2.0
#include "../src/catalog_chocolatey_nuspec_metadata.hpp"

#include <cassert>
#include <stdexcept>
#include <string>

using namespace cx;
using namespace cx::upstream_native;

namespace {

ChocolateyNuspecMetadata fixture() {
    ChocolateyNuspecMetadata input;
    input.id = "Example.Tool";
    input.version = "2.4.0-beta.1";
    input.description = "Local tool metadata";
    input.artifact_coordinate = "Example.Tool/2.4.0-beta.1";
    input.target_frameworks = {"net48", "net8.0"};
    input.dependency_groups = {
        {std::string("net48"), {
            {"Runtime.One", "[1.0,2.0)", NuspecDependencyKind::package},
            {"System.Xml", "", NuspecDependencyKind::framework_assembly},
            {"Desktop.Runtime", "[4.8,)", NuspecDependencyKind::prerequisite}}},
        {std::string("net8.0"), {
            {"Runtime.One", "[3.0]", NuspecDependencyKind::package}}},
        {std::nullopt, {}}
    };
    return input;
}

template<class Exception, class Function>
void expect_exception(Function function) {
    bool caught = false;
    try { function(); }
    catch (const Exception&) { caught = true; }
    assert(caught);
}

void test_projection() {
    auto result = project_chocolatey_nuspec(fixture());
    assert(result.name == "Example.Tool");
    assert(result.native_id == "Example.Tool");
    assert(result.version == "2.4.0-beta.1");
    assert(result.metadata.at("description") == "Local tool metadata");
    assert(result.metadata.at("artifact_coordinate") == "Example.Tool/2.4.0-beta.1");
    assert(result.metadata.at("target_frameworks").size() == 2);
    assert(result.dependencies.size() == 4);
    assert(result.dependencies.at(0).at("requirement") == "[1.0,2.0)");
    assert(result.dependencies.at(0).at("role") == "package");
    assert(result.dependencies.at(0).at("target_framework") == "net48");
    assert(result.dependencies.at(1).at("role") == "framework_assembly");
    assert(result.dependencies.at(2).at("role") == "prerequisite");
    assert(result.dependencies.at(3).at("requirement") == "[3.0]");
    assert(result.dependencies.at(3).at("target_framework") == "net8.0");
    assert(result.dependencies.at(3).at("group_index") == 1);
    const auto& groups = result.metadata.at("dependency_groups");
    assert(groups.size() == 3);
    assert(groups.at(2).at("target_framework").is_null());
    assert(groups.at(2).at("dependencies").empty());
}

void test_bounds() {
    auto input = fixture();
    NuspecMetadataBounds bounds;
    bounds.max_frameworks = 1;
    expect_exception<std::length_error>([&] { project_chocolatey_nuspec(input, bounds); });
    bounds = {};
    bounds.max_groups = 2;
    expect_exception<std::length_error>([&] { project_chocolatey_nuspec(input, bounds); });
    bounds = {};
    bounds.max_dependencies = 3;
    expect_exception<std::length_error>([&] { project_chocolatey_nuspec(input, bounds); });
    bounds.max_dependencies = 4;
    assert(project_chocolatey_nuspec(input, bounds).dependencies.size() == 4);
    bounds = {};
    bounds.max_string_bytes = 3;
    expect_exception<std::length_error>([&] { project_chocolatey_nuspec(input, bounds); });
    bounds = {};
    bounds.max_total_string_bytes = 20;
    expect_exception<std::length_error>([&] { project_chocolatey_nuspec(input, bounds); });
}

void test_invalid_input() {
    auto input = fixture();
    input.id.clear();
    expect_exception<std::invalid_argument>([&] { project_chocolatey_nuspec(input); });
    input = fixture();
    input.dependency_groups[0].target_framework = "";
    expect_exception<std::invalid_argument>([&] { project_chocolatey_nuspec(input); });
    input = fixture();
    input.dependency_groups[0].dependencies[0].kind = static_cast<NuspecDependencyKind>(99);
    expect_exception<std::invalid_argument>([&] { project_chocolatey_nuspec(input); });
    input = fixture();
    input.description = std::string("a\0b", 3);
    expect_exception<std::invalid_argument>([&] { project_chocolatey_nuspec(input); });
}

void test_unqualified_group() {
    auto input = fixture();
    input.dependency_groups = {{std::nullopt, {{"Common", "", NuspecDependencyKind::package}}}};
    auto result = project_chocolatey_nuspec(input);
    assert(result.dependencies.at(0).at("target_framework").is_null());
    assert(result.dependencies.at(0).at("requirement") == "");
}

} // namespace

int main() {
    test_projection();
    test_bounds();
    test_invalid_input();
    test_unqualified_group();
}
