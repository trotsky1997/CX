// SPDX-License-Identifier: Apache-2.0
#include "../src/msvc_dependency_context.hpp"

#include <cassert>

// Standalone source-only test entry point. Link with the dependency context,
// dependency report parser and the project's normal cx support library.
namespace {
using namespace cx;
using namespace cx::msvc;

Path test_directory() {
#ifdef _WIN32
    return path("C:/project");
#else
    return path("/project");
#endif
}

DependencyContext make_context() {
    DependencyContext context;
    context.directory = test_directory();
    context.source = path("src/unit.cpp");
    context.action.sources = {"src/unit.cpp"};
    context.action.toolset = "msvc-toolset-1";
    context.action.sdk = "sdk-1";
    context.action.target = "x64";
    context.action.environment = {{"INCLUDE", "include;generated"}, {"LIB", "lib"}};
    context.module_ifcs = {{"math", "ifc/math.ifc"}};
    context.header_ifcs = {{"config.hpp", "ifc/config.ifc"}};
    context.generated_by = {{"generated/config.hpp", "config-generator"},
                            {"ifc/config.ifc", "header-unit-builder"},
                            {"unused.hpp", "unused-generator"}};
    context.identities = {{"toolset", "msvc-toolset-1"}, {"generator", "config-v1"}};
    return context;
}

Json msvc_document() {
    return Json{{"Version", "1.2"}, {"Data", Json{{"Source", "src/unit.cpp"},
        {"Output", "obj/unit.obj"},
        {"Includes", Json::array({"generated/config.hpp", Json{{"Path", "include/base.hpp"}},
                                  "generated/./config.hpp"})},
        {"ImportedModules", Json::array({Json{{"Name", "math"}, {"BMI", "ifc/math.ifc"}}})},
        {"ImportedHeaderUnits", Json::array({Json{{"Header", "config.hpp"},
            {"Source", "generated/config.hpp"}, {"BMI", "ifc/config.ifc"}}})}}}};
}

string absolute_name(const string& name) {
    return u8((test_directory() / path(name)).lexically_normal());
}

void test_generated_header_and_ifcs() {
    auto context = make_context();
    const auto result = dependency_context_report(msvc_document(), context, context.identities);
    assert(result.at("source") == absolute_name("src/unit.cpp"));
    assert(result.at("primaryOutput") == absolute_name("obj/unit.obj"));
    assert(result.at("headers").size() == 2);
    assert(result.at("ifcs").size() == 2);
    assert(result.at("ifcs")[0].at("path") == absolute_name("ifc/math.ifc"));
    assert(result.at("ifcs")[1].at("path") == absolute_name("ifc/config.ifc"));
    assert(result.at("generators").size() == 2);
    assert(result.at("complete") == true);
    assert(result.at("unresolved").empty());
    assert(result.at("identityChanges").empty());
    assert(!result.at("action").contains("environment"));
    assert(result.at("action").at("environmentKeys").size() == 2);
}

void test_declared_identity_changes() {
    auto context = make_context();
    const auto previous = context.identities;
    context.identities["generator"] = "config-v2";
    context.identities.erase("toolset");
    context.identities["sdk"] = "sdk-2";
    const auto result = dependency_context_report(msvc_document(), context, previous);
    const auto& changes = result.at("identityChanges");
    assert(changes.size() == 3);
    assert(changes[0].at("identity") == "generator");
    assert(changes[0].at("reason") == "changed");
    assert(changes[0].at("previous") == "config-v1");
    assert(changes[0].at("current") == "config-v2");
    assert(changes[1].at("reason") == "added");
    assert(changes[2].at("reason") == "removed");
    assert(result.at("identityReasons")[0] == "declared_identities_changed");
    const auto first = dependency_context_report(msvc_document(), context);
    assert(first.at("identityReasons")[0] == "no_previous_identities");
}

void test_unbound_ifc() {
    auto context = make_context();
    context.module_ifcs.clear();
    const auto result = dependency_context_report(msvc_document(), context);
    assert(result.at("complete") == false);
    assert(result.at("unresolved").size() == 1);
    assert(result.at("unresolved")[0].at("path") == absolute_name("ifc/math.ifc"));
    assert(result.at("unresolved")[0].at("declared") == false);
}

void test_p1689_selection() {
    const auto context = make_context();
    const Json document{{"version", 1}, {"rules", Json::array({
        Json{{"source-path", "src/other.cpp"}, {"requires", Json::array()}},
        Json{{"source-path", "src/unit.cpp"}, {"requires", Json::array({
            Json{{"logical-name", "math"}},
            Json{{"logical-name", "config.hpp"}, {"lookup-method", "include-quote"},
                 {"source-path", "generated/config.hpp"}}})}}})}};
    const auto result = dependency_context_report(document, context);
    assert(result.at("schema") == "p1689");
    assert(result.at("ifcs").size() == 2);
    assert(result.at("headers").empty());
    assert(result.at("generators").size() == 2);
    assert(result.at("complete") == true);
}

void test_single_rule_source_hint() {
    const Json document{{"version", 1}, {"rules", Json::array({
        Json{{"primary-output", "obj/unit.obj"}, {"requires", Json::array({
            Json{{"logical-name", "missing"}}})}}})}};
    const auto result = dependency_context_report(document, make_context());
    assert(result.at("source") == absolute_name("src/unit.cpp"));
    assert(result.at("unresolved")[0].at("path").is_null());
    assert(result.at("complete") == false);
}
} // namespace

int main() {
    test_generated_header_and_ifcs();
    test_declared_identity_changes();
    test_unbound_ifc();
    test_p1689_selection();
    test_single_rule_source_hint();
}
