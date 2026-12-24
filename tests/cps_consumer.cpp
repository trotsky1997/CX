// SPDX-License-Identifier: Apache-2.0
#include "../src/cps_consumer.hpp"
#include "../src/manifest.hpp"
#include "../src/msvc_backend.hpp"
#include <algorithm>
#include <iostream>
#include <stdexcept>

namespace {
using namespace cx;
void require(bool value, const char* message) { if (!value) throw std::runtime_error(message); }
template<class Action> void rejected(Action action, const char* reason = nullptr) {
    try { action(); }
    catch (const internal::Failure& error) {
        require(error.code == "cps" || error.code == "native", "CPS failure must use the existing typed failure boundary");
        if (reason) require(string(error.what()).find(reason) != string::npos, "unexpected CPS failure reason");
        return;
    }
    throw std::runtime_error("expected CPS rejection");
}
Json request(const Path& fixtures, const string& name = "Demo") {
    Json result = {{"cps", name}, {"descriptor", u8(fixtures / "installed/lib/cps" / path(name) / path(name + ".cps"))}};
    if (name == "Demo") result.update({{"version", "1.2.0"}, {"exact", true},
                                       {"components", Strings{"headers"}}, {"configuration", "Debug"}});
    return result;
}
Node consumer() {
    return {"app", "app", {}, false, {{"name", "app"}, {"cpp", 23}}, {"cps:app:demo"}, {}};
}
void material_and_backend(const Path& fixtures) {
    Options options;
    auto owner = consumer();
    auto dependency = cps_dependency_node("cps:app:demo", request(fixtures), fixtures, host(), owner.cfg, options);
    require(installed_cps(dependency), "installed node discriminator");
    require(dependency.registry.is_null(), "installed usage must not impersonate a source registry");
    require(dependency.cfg.at("installedCps").at("locks").size() == 2, "selected transitive component records retained");
    Plan plan;
    plan.root = fixtures;
    plan.target = host();
    plan.nodes = {{owner.id, owner}, {dependency.id, dependency}};
    const auto gnu = cps_backend_arguments(plan, owner, "gnu");
    const auto include = "-I" + u8(fixtures / "installed/include");
    require(std::find(gnu.at("compile").begin(), gnu.at("compile").end(), Json(include)) != gnu.at("compile").end(), "actual include directory reaches compiler argv");
    require(std::find(gnu.at("compile").begin(), gnu.at("compile").end(), Json("-DDEMO_DEBUG=1")) != gnu.at("compile").end(), "explicit Debug definition selected");
    require(gnu.at("link").empty(), "header component creates no invented library");
    const auto msvc = cps_backend_arguments(plan, owner, "msvc");
    require(std::find(msvc.at("compile").begin(), msvc.at("compile").end(), Json("/DDEMO_DEBUG=1")) != msvc.at("compile").end(), "MSVC consumes its actual argument adapter");
    require(std::find(msvc.at("compile").begin(), msvc.at("compile").end(), Json("/I" + u8(fixtures / "installed/bar/include"))) != msvc.at("compile").end(), "transitive include reaches MSVC");
    require(std::none_of(gnu.at("compile").begin(), gnu.at("compile").end(), [](const Json& x) { return x.get<string>().starts_with("-std="); }),
            "a minimum feature must not lower the consumer's chosen C++ standard");
    auto expression = request(fixtures); expression["version"] = ">=1.0 && <2.0"; expression["exact"] = false;
    const auto constrained = cps_dependency_node("cps:app:demo", expression, fixtures, host(), owner.cfg, options);
    require(installed_cps(constrained), "normal installed dependency selection consumes explicit version expressions");
    expression["version"] = ">=2.0 && <3.0";
    rejected([&] { (void)cps_dependency_node("cps:app:demo", expression, fixtures, host(), owner.cfg, options); });
}
void constraints_and_lock(const Path& fixtures) {
    Options options;
    const auto cfg = consumer().cfg;
    auto req = request(fixtures);
    auto before = cps_dependency_node("cps:app:demo", req, fixtures, host(), cfg, options);
    options.locked = true;
    auto restored = cps_dependency_node("cps:app:demo", req, fixtures, host(), cfg, options, {{"config", before.cfg}});
    require(restored.cfg == before.cfg, "unchanged local identity restores existing lock");
    req["configuration"] = "Release";
    rejected([&] { cps_dependency_node("cps:app:demo", req, fixtures, host(), cfg, options, {{"config", before.cfg}}); }, "retained");
    options.locked = false;
    req = request(fixtures);
    req["version"] = "2.0.0";
    rejected([&] { cps_dependency_node("cps:app:demo", req, fixtures, host(), cfg, options); }, "satisfies");
    req = request(fixtures);
    req["configuration"] = "Absent";
    rejected([&] { cps_dependency_node("cps:app:demo", req, fixtures, host(), cfg, options); });
    rejected([&] { cps_dependency_node("cps:app:missing", request(fixtures, "Missing"), fixtures, host(), cfg, options); }, "absent");
}
void unsafe_options_and_plan(const Path& fixtures) {
    Options options;
    auto owner = consumer();
    auto unsafe = cps_dependency_node("cps:app:demo", request(fixtures, "Unsafe"), fixtures, host(), owner.cfg, options);
    Plan plan;
    plan.target = host();
    plan.nodes = {{owner.id, owner}, {unsafe.id, unsafe}};
    rejected([&] { cps_backend_arguments(plan, owner, "gnu"); }, "unsupported option");
    options.command = "tree";
    Project project(fixtures / "project");
    const auto resolved = plans(project, options);
    require(resolved.size() == 1, "ordinary project resolver returns one target plan");
    const auto& graph = resolved.front();
    require(graph.nodes.at(graph.roots.front()).deps == Strings{"cps:cps-consumer:demo"}, "normal dependency edge uses installed node");
    require(installed_cps(graph.nodes.at("cps:cps-consumer:demo")), "CPS is in the actual ordinary build graph");
    require(graph.order.front() == "cps:cps-consumer:demo", "installed dependency precedes source consumer");
}
void msvc_project_path(const Path& fixtures) {
    auto cfg = check_manifest(read_manifest(fixtures / "project"), fixtures / "project/cx.toml", false);
    cfg["toolchain"]["compiler"] = "msvc";
    cfg["safety"] = {{"mode", "legacy"}};
    const Json descriptor = {{"format", "cx-msvc-toolchain/1"}, {"family", "msvc"},
        {"host", "x64"}, {"target", "x64"}, {"toolsetVersion", "14.40"}, {"sdkVersion", "10.0.26100.0"},
        {"capabilities", {{"sourceDependencies", true}}}};
    Options options;
    const auto input = msvc::project_input(fixtures / "project", cfg, options, &descriptor);
    require(input.at("target").at("cpsMaterials").size() == 1, "normal MSVC project records installed material identity");
    require(!input.at("units").empty(), "normal MSVC source unit retained");
    require(std::find(input.at("units").front().at("defines").begin(), input.at("units").front().at("defines").end(), Json("DEMO_DEBUG=1")) != input.at("units").front().at("defines").end(),
            "actual MSVC project unit receives CPS configuration definition");
}
}
int main(int argc, char** argv) {
    if (argc != 2) { std::cerr << "usage: cx-cps-consumer-unit FIXTURE_DIRECTORY\n"; return 2; }
    try {
        const auto fixtures = cx::fs::absolute(cx::path(argv[1])).lexically_normal();
        material_and_backend(fixtures);
        constraints_and_lock(fixtures);
        unsafe_options_and_plan(fixtures);
        msvc_project_path(fixtures);
        std::cout << "CPS ordinary dependency consumer units\n";
        return 0;
    } catch (const std::exception& error) {
        std::cerr << error.what() << '\n';
        return 1;
    }
}

