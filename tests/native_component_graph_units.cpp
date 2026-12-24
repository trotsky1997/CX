#include "native_components.hpp"

#include <stdexcept>
#include <string>

namespace {

using cx::Json;
using cx::internal::Failure;

void require(bool condition, const std::string &message) {
    if (!condition) throw std::runtime_error(message);
}

void expect_failure(const Json &input, const std::string &code) {
    try {
        (void)cx::native_component_graph(input);
    } catch (const Failure &failure) {
        require(failure.code == code, "expected failure code '" + code + "', got '" + failure.code + "'");
        return;
    }
    throw std::runtime_error("expected native component graph failure '" + code + "'");
}

void test_transitive_closure_and_order() {
    const Json input = {
        {"selected", {"app"}},
        {"components", {
            {"app", {{"dependencies", {"core", "ui"}}, {"kind", "executable"}}},
            {"core", {{"dependencies", {"base"}}, {"kind", "static"}}},
            {"ui", {{"dependencies", {"base"}}, {"kind", "shared"}}},
            {"base", {{"kind", "library"}}}
        }}
    };

    const Json result = cx::native_component_graph(input);
    require(result.at("selected") == Json({"app"}), "selected roots should be preserved");
    require(result.at("order") == Json({"base", "core", "ui", "app"}),
            "dependencies should precede dependents in depth-first order");
    require(result.at("build") == result.at("order"), "build order should match dependency order");
    require(result.at("link") == Json({"base", "core", "ui"}),
            "link order should include library kinds and omit the executable");
}

void test_missing_dependencies_and_cycles() {
    expect_failure(Json{
        {"selected", {"app"}},
        {"components", {{"app", {{"dependencies", {"absent"}}}}}}
    }, "native-component-missing");

    expect_failure(Json{
        {"selected", {"absent"}},
        {"components", Json::object()}
    }, "native-component-missing");

    expect_failure(Json{
        {"selected", {"alpha"}},
        {"components", {
            {"alpha", {{"dependencies", {"beta"}}}},
            {"beta", {{"dependencies", {"alpha"}}}}
        }}
    }, "native-component-cycle");
}

void test_artifact_collision() {
    expect_failure(Json{
        {"selected", {"app"}},
        {"components", {
            {"app", {{"dependencies", {"left", "right"}}}},
            {"left", {{"artifacts", {"libshared.a"}}}},
            {"right", {{"artifacts", {"libshared.a"}}}}
        }}
    }, "native-component-collision");
}

void test_maintainer_and_runtime_selection() {
    const Json input = {
        {"selected", {"app"}},
        {"components", {
            {"app", {{"dependencies", {"maint-tool", "runtime"}}, {"kind", "executable"}}},
            {"maint-tool", {{"maintainer", true}, {"kind", "static"}}},
            {"runtime", {{"runtime", true}, {"kind", "static"}}}
        }}
    };
    const Json result = cx::native_component_graph(input);
    require(result.at("order") == Json({"runtime", "app"}),
            "implicit maintainer dependencies should be skipped while runtime dependencies remain selected");
    require(result.at("install") == Json({"runtime"}), "runtime components should be installed");

    Json explicit_maintainer = input;
    explicit_maintainer["selected"] = Json({"maint-tool"});
    const Json explicit_result = cx::native_component_graph(explicit_maintainer);
    require(explicit_result.at("order") == Json({"maint-tool"}),
            "an explicitly selected maintainer component should be included");
    require(explicit_result.at("install").empty(), "non-runtime maintainer components should not be installed");

    Json include_maintainer = input;
    include_maintainer["includeMaintainer"] = true;
    const Json included_result = cx::native_component_graph(include_maintainer);
    require(included_result.at("order") == Json({"maint-tool", "runtime", "app"}),
            "includeMaintainer should include maintainer dependencies in dependency order");
}

} // namespace

int main() {
    test_transitive_closure_and_order();
    test_missing_dependencies_and_cycles();
    test_artifact_collision();
    test_maintainer_and_runtime_selection();
    return 0;
}
