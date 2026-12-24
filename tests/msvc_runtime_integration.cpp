// SPDX-License-Identifier: Apache-2.0
#include "../src/msvc_runtime_integration.hpp"
#include "msvc_runtime_test_files.hpp"
#include <cassert>
using namespace cx;
using namespace cx::msvc;
using namespace cx::tests::msvc_files;
namespace {
template<class Action> void rejects(Action action) {
    bool rejected = false; try { action(); } catch (const internal::Failure&) { rejected = true; }
    assert(rejected);
}
}
int main() {
    TempDirectory arena;
    const auto root = std::filesystem::absolute(arena.dir).lexically_normal();
    std::filesystem::create_directories(root / "one"); std::filesystem::create_directories(root / "two");
    put(root / "one/Alpha.dll", "declared Alpha fixture");
    put(root / "two/Beta.DLL", "declared Beta fixture");
    Json target{{"kind", "app"}, {"directory", u8(root)}, {"output", "app/owned.exe"},
        {"runtimeFiles", Json::array({"one/Alpha.dll", "two/Beta.DLL"})},
        {"runtimeDirectories", Json::array({u8(root / "original-search")})},
        {"runtimeStage", {{"directory", "delivered"}}}};
    const auto request = runtime_stage_request(target);
    assert(request.at("enabled") == true && request.at("files").size() == 2);
    assert(!std::filesystem::exists(root / "delivered"));
    const auto report = stage_run_runtime(target);
    assert(report.at("ok") == true && report.at("copied").size() == 2);
    assert(get(root / "delivered/Alpha.dll") == "declared Alpha fixture");
    assert(get(root / "delivered/Beta.DLL") == "declared Beta fixture");
    assert(target.at("runtimeDirectories")[0] == u8(root / "delivered"));
    assert(target.at("runtimeDirectories")[1] == u8(root / "original-search"));
    assert(target.at("stagedRuntimeFiles").size() == 2);
    assert(stage_run_runtime(target).at("ok") == false);
    put(root / "one/Alpha.dll", "explicit replacement");
    target["runtimeStage"]["replace"] = true;
    assert(stage_run_runtime(target).at("ok") == true);
    assert(get(root / "delivered/Alpha.dll") == "explicit replacement");
    auto collision = target;
    put(root / "two/Alpha.dll", "other owner");
    collision["runtimeFiles"] = Json::array({"one/Alpha.dll", "two/Alpha.dll"});
    collision["runtimeStage"]["directory"] = "collision";
    const auto failed = stage_run_runtime(collision);
    assert(failed.at("ok") == false && failed.at("copied").empty());
    assert(!std::filesystem::exists(root / "collision/Alpha.dll"));
    auto alias = target;
    alias["runtimeFiles"] = Json::array({"one/Alpha.dll"});
    alias["runtimeStage"]["directory"] = "one";
    assert(stage_run_runtime(alias).at("ok") == false);
    auto disabled = target; disabled.erase("runtimeStage");
    assert(stage_run_runtime(disabled).at("enabled") == false);
    auto foreign = target; foreign["runtimeFiles"] = Json::array({"library.so"});
    rejects([&] { runtime_stage_request(foreign); });
    auto remote = target; remote["runtimeStage"]["directory"] = "https://example.invalid/files";
    rejects([&] { runtime_stage_request(remote); });
    auto owned = target;
    owned["runtimeDllDeclarations"] = Json::array({{{"source", "one/Alpha.dll"}, {"dependency", "workspace:Alpha"}}});
    assert(runtime_stage_request(owned).at("files")[0].at("dependency") == "workspace:Alpha");
    auto selection=target;
    selection["runtimeStage"]["selection"]={{"imports",Strings{"alpha.DLL","KERNEL32.dll"}},
        {"systemDlls",Strings{"kernel32.DLL"}}};
    selection["runtimeStage"]["directory"]="selected-runtime";
    selection["abi"]={{"family","msvc"},{"target","x64"},{"configuration","dev"}};
    const auto selected=runtime_stage_request(selection);
    assert(selected.at("files").size()==1 && selected.at("files")[0].at("source")==u8(root/"one/Alpha.dll"));
    assert(selected.at("selection").at("source")=="explicit-import-metadata");
    const auto delivered=stage_run_runtime(selection);
    assert(delivered.at("ok")==true && delivered.at("copied").size()==1);
    assert(!std::filesystem::exists(root/"selected-runtime/Beta.DLL"));
    selection["runtimeStage"]["selection"]["imports"]=Strings{"missing.dll"};
    rejects([&] { runtime_stage_request(selection); });
    selection["runtimeStage"]["selection"]["imports"]=Strings{"Alpha.dll"};
    selection["runtimeStage"]["selection"]["importLibraryDlls"]=Strings{"Alpha.dll"};
    rejects([&] { runtime_stage_request(selection); });
}
