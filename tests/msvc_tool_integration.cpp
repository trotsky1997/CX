// SPDX-License-Identifier: Apache-2.0
#include "msvc_backend.hpp"
#include "backend_extensions.hpp"
#include "msvc_response_import.hpp"
#include "msvc_resource_dependencies.hpp"
#include <algorithm>
#include <cassert>
using namespace cx;
namespace {
bool contains(const Json& values, const string& text) { return std::find(values.begin(), values.end(), Json(text)) != values.end(); }
template<class Action> void rejects(Action action) { bool rejected = false; try { action(); } catch (...) { rejected = true; } assert(rejected); }
}
int main() {
    Temp arena;
    const auto root = fs::absolute(arena.dir).lexically_normal();
    fs::create_directories(root / "flags"); fs::create_directories(root / "src/nested"); fs::create_directories(root / "assets");
    write(root / "shared.rsp", "/Zc:__cplusplus\n");
    write(root / "flags/compile.rsp", "/W4 @../shared.rsp\n");
    write(root / "link.rsp", "/OPT:REF\n");
    write(root / "src/app.cpp", "int main() { return 0; }\n");
    write(root / "src/app.rc", "#include \"resource.h\"\nID_DATA RCDATA \"payload.bin\"\nID_UNKNOWN RCDATA GENERATED_NAME\n");
    write(root / "src/resource.h", "#include \"nested/asset.h\"\n");
    write(root / "src/nested/asset.h", "ID_ICON ICON \"../../assets/app.ico\"\n");
    write(root / "src/payload.bin", "data"); write(root / "assets/app.ico", "explicit fixture bytes");
    const Json descriptor{{"format", "cx-msvc-toolchain/1"}, {"family", "msvc"}, {"target", "x64"},
        {"tools", {{"cl", "cl.exe"}, {"link", "link.exe"}, {"lib", "lib.exe"}, {"rc", "rc.exe"}}}, {"environment", Json::object()}};
    Json unit{{"directory", u8(root)}, {"source", "src/app.cpp"}, {"object", "out/app.obj"},
        {"standard", 20}, {"options", Json::array({"@flags/compile.rsp"})}};
    const auto compile = msvc::compile_action(descriptor, unit);
    assert(contains(compile.at("arguments"), "/W4") && contains(compile.at("arguments"), "/Zc:__cplusplus"));
    assert(!contains(compile.at("arguments"), "@flags/compile.rsp"));
    assert(contains(compile.at("inputs"), u8(root / "flags/compile.rsp")) && contains(compile.at("inputs"), u8(root / "shared.rsp")));
    assert(compile.at("metadata").at("responseImport").at("files").size() == 2);
    Json target{{"kind", "app"}, {"directory", u8(root)}, {"output", "out/app.exe"},
        {"objects", Json::array({"out/app.obj"})}, {"options", Json::array({"@link.rsp"})},
        {"resources", Json::array({{{"source", "src/app.rc"}, {"output", "out/app.res"}}})}};
    const auto actions = msvc::link_actions(descriptor, target);
    assert(actions.size() == 2 && actions[0].at("kind") == "resource" && actions[1].at("kind") == "link");
    const auto& resource = actions[0];
    for (const auto& name : {"src/resource.h", "src/nested/asset.h", "src/payload.bin", "assets/app.ico"})
        assert(contains(resource.at("inputs"), u8(root / name)));
    const auto& graph = resource.at("metadata").at("resourceDependencies");
    assert(graph.at("files").size() == 3 && graph.at("complete") == false && graph.at("preprocessing") == "not-evaluated");
    assert(graph.at("diagnostics").size() == 1 && graph.at("diagnostics")[0].at("source") == u8(root / "src/app.rc"));
    assert(contains(actions[1].at("arguments"), "/OPT:REF") && contains(actions[1].at("inputs"), u8(root / "link.rsp")));
    const Json request{{"descriptor", descriptor}, {"units", Json::array({unit})}, {"target", target}};
    const auto plan = msvc::make_plan(root, request, false);
    assert(plan.at("actions").size() == 3 && plan.at("actions")[1].at("metadata").contains("resourceDependencies"));
    const auto database = msvc::compilation_database(plan);
    assert(database.at("commands").size() == 1 && contains(database.at("commands")[0].at("arguments"), "/Zc:__cplusplus"));
    // Imported external action records may supply an actual local @file
    // without CX writer metadata; compdb reads it through the same importer.
    write(root / "full.rsp", "/c /DREAL=1 \"src/app.cpp\"\n");
    auto external = compile; external["arguments"] = Json::array({"@full.rsp"}); external.erase("metadata");
    auto external_plan = plan; external_plan["actions"] = Json::array({external});
    const auto imported = msvc::compilation_database(external_plan);
    assert(imported.at("commands").size() == 1 && contains(imported.at("commands")[0].at("arguments"), "/DREAL=1"));
    write(root / "owned.rsp", "/Foother.obj\n"); unit["options"] = Json::array({"@owned.rsp"});
    rejects([&] { (void)msvc::compile_action(descriptor, unit); });
    write(root / "cycle.rsp", "@cycle.rsp\n");
    rejects([&] { (void)msvc::import_response_arguments(Json::array({"@cycle.rsp"}), root); });
}
