// SPDX-License-Identifier: Apache-2.0
#include "cps.hpp"

#include <cassert>
#include <string>
#include <vector>

namespace {
using namespace cx;
using namespace cx::cps;

Package package(string name, string version, string descriptor,
                Strings defaults = {"core"}) {
    Package result;
    result.name = std::move(name);
    result.version = std::move(version);
    result.cps_version = "0.15.0";
    result.version_schema = "simple";
    result.descriptor = Path(descriptor);
    result.prefix = Path("/installed/" + result.name);
    result.default_components = std::move(defaults);
    result.configurations = {"Debug", "Release"};
    return result;
}

Json attributes(Strings includes = {}, Strings libraries = {},
                Strings requires = {}, Strings compile_requires = {},
                Strings link_requires = {}, Strings dyld_requires = {}) {
    Json result = Json::object();
    if (!includes.empty()) result["includes"] = std::move(includes);
    if (!libraries.empty()) result["link_libraries"] = std::move(libraries);
    if (!requires.empty()) result["requires"] = std::move(requires);
    if (!compile_requires.empty()) result["compile_requires"] = std::move(compile_requires);
    if (!link_requires.empty()) result["link_requires"] = std::move(link_requires);
    if (!dyld_requires.empty()) result["dyld_requires"] = std::move(dyld_requires);
    return result;
}

void component(Package& package, const string& name, Json debug) {
    package.components[name] = {
        {"type", "interface"},
        {"configurations", {{"Debug", std::move(debug)}, {"Release", Json::object()}}}
    };
}

ResolveOptions debug_options() {
    ResolveOptions options;
    options.preferences = {"Debug", "Release"};
    return options;
}

bool selected(const Resolution& result, const string& qualified,
              const string& configuration = "Debug") {
    for (const auto& item : result.selected)
        if (item.at("name") == qualified && item.at("configuration") == configuration)
            return true;
    return false;
}

void selected_fields_and_same_package_reference() {
    auto root = package("app", "1.2.0", "/installed/app/cps/app.json");
    component(root, "app", attributes({}, {"app"}, {"app:base"}));
    component(root, "base", attributes({"/installed/app/include"}));

    auto result = resolve({root}, {"app:app"}, debug_options());
    assert(result);
    assert(result->selected.size() == 2);
    const auto& selected_app = result->selected.at(0);
    assert(selected_app.at("package") == "app");
    assert(selected_app.at("name") == "app:app");
    assert(selected_app.at("version") == "1.2.0");
    assert(selected_app.at("descriptor") == "/installed/app/cps/app.json");
    assert(selected_app.at("component") == "app");
    assert(selected_app.at("configuration") == "Debug");
    assert(selected_app.at("attributes").is_object());
    assert(selected_app.at("compile").get<bool>());
    assert(selected_app.at("link").get<bool>());
    assert(selected_app.at("runtime").get<bool>());
    assert(selected(*result, "app:base"));
    assert(result->usage.includes == Strings{"/installed/app/include"});
    assert(result->usage.link_libraries == Strings{"app"});
}

void external_package_requirement_version_and_default_component() {
    auto app = package("app", "1.0.0", "/installed/app/cps/app.json");
    app.requirements["math"] = {{"version", "2.1.0"}, {"components", {"solver"}}};
    component(app, "app", attributes({}, {"app"}, {"math"}));

    auto math = package("math", "2.1.0", "/installed/math/cps/math.json", {"solver"});
    component(math, "solver", attributes({"/installed/math/include"}, {"solver"}));
    auto result = resolve({app, math}, {"app:app"}, debug_options());
    assert(result);
    assert(selected(*result, "math:solver"));

    app.requirements["math"]["version"] = "3.0.0";
    auto mismatch = resolve({app, math}, {"app:app"}, debug_options());
    assert(!mismatch);
    assert(mismatch.error().code == "cps-missing-package");
}

void compile_link_and_runtime_requirements_propagate_modes() {
    auto root = package("root", "1.0.0", "/installed/root/cps/root.json");
    auto dep = package("dep", "1.0.0", "/installed/dep/cps/dep.json");
    auto runtime = package("runtime", "1.0.0", "/installed/runtime/cps/runtime.json");
    root.requirements["dep"] = Json::object();
    root.requirements["runtime"] = Json::object();
    component(root, "core", attributes({"/installed/root/include"}, {"root"}, {},
                                         {"dep"}, {"dep"}, {"runtime"}));
    component(dep, "core", attributes({"/installed/dep/include"}, {"dep"}));
    component(runtime, "core", attributes({"/installed/runtime/include"}, {"runtime"}));

    auto result = resolve({root, dep, runtime}, {"root"}, debug_options());
    assert(result);
    assert(selected(*result, "dep:core"));
    assert(selected(*result, "runtime:core"));
    bool dep_compile = false, dep_link = false, runtime_link = false, runtime_runtime = false;
    for (const auto& item : result->selected) {
        if (item.at("name") == "dep:core") {
            dep_compile = item.at("compile").get<bool>();
            dep_link = item.at("link").get<bool>();
        }
        if (item.at("name") == "runtime:core") {
            runtime_link = item.at("link").get<bool>();
            runtime_runtime = item.at("runtime").get<bool>();
        }
    }
    assert(dep_compile && dep_link);
    assert(!runtime_link && runtime_runtime);
}

void static_diamond_orders_requester_before_dependencies() {
    auto top = package("top", "1.0.0", "/installed/top/cps/top.json");
    auto left = package("left", "1.0.0", "/installed/left/cps/left.json");
    auto right = package("right", "1.0.0", "/installed/right/cps/right.json");
    auto common = package("common", "1.0.0", "/installed/common/cps/common.json");
    top.requirements["left"] = Json::object();
    top.requirements["right"] = Json::object();
    left.requirements["common"] = Json::object();
    right.requirements["common"] = Json::object();
    component(top, "core", attributes({}, {"top"}, {"left", "right"}));
    component(left, "core", attributes({}, {"left"}, {"common"}));
    component(right, "core", attributes({}, {"right"}, {"common"}));
    component(common, "core", attributes({}, {"common"}));

    auto result = resolve({top, left, right, common}, {"top"}, debug_options());
    assert(result);
    const auto& libraries = result->usage.link_libraries;
    const auto top_pos = std::find(libraries.begin(), libraries.end(), "top");
    const auto left_pos = std::find(libraries.begin(), libraries.end(), "left");
    const auto right_pos = std::find(libraries.begin(), libraries.end(), "right");
    const auto common_pos = std::find(libraries.begin(), libraries.end(), "common");
    assert(top_pos < left_pos && top_pos < right_pos);
    assert(left_pos < common_pos && right_pos < common_pos);
}

void dependency_cycles_are_rejected() {
    auto a = package("a", "1.0.0", "/installed/a/cps/a.json");
    auto b = package("b", "1.0.0", "/installed/b/cps/b.json");
    a.requirements["b"] = Json::object();
    b.requirements["a"] = Json::object();
    component(a, "core", attributes({}, {}, {"b"}));
    component(b, "core", attributes({}, {}, {"a"}));

    auto result = resolve({a, b}, {"a"}, debug_options());
    assert(!result);
    assert(result.error().code == "cps-cycle");
}
} // namespace

int main() {
    selected_fields_and_same_package_reference();
    external_package_requirement_version_and_default_component();
    compile_link_and_runtime_requirements_propagate_modes();
    static_diamond_orders_requester_before_dependencies();
    dependency_cycles_are_rejected();
}
