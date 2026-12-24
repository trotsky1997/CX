// SPDX-License-Identifier: Apache-2.0
#include "../src/msvc_backend.hpp"
#include "../src/msvc_runtime_integration.hpp"
#include <algorithm>
#include <cassert>
using namespace cx;
namespace {
bool contains(const Json& values, const string& text) { return std::find(values.begin(), values.end(), Json(text)) != values.end(); }
}
int main() {
    Temp arena;
    const auto root = fs::absolute(arena.dir).lexically_normal();
    const Json toolchain{{"format", "cx-msvc-toolchain/1"}, {"family", "msvc"}, {"host", "x64"}, {"target", "x64"},
        {"toolsetVersion", "14.fixture"}, {"sdkVersion", "10.fixture"},
        {"tools", {{"cl", "cl.exe"}, {"link", "link.exe"}, {"lib", "lib.exe"}, {"rc", "rc.exe"}, {"mt", "mt.exe"}}},
        {"environment", {{"PATH", "declared-child-path"}}}};
    Json target{{"kind", "shared"}, {"directory", u8(root)}, {"output", "out/Shared.dll"},
        {"objects", Json::array({"out/shared.obj"})}, {"importLibrary", "out/Shared.lib"},
        {"exp", "out/Shared.exp"}, {"debug", true}, {"pdb", "out/Shared.pdb"}, {"definitionFile", "Shared.def"},
        {"manifest", {{"mode", "mt"}, {"inputs", Json::array({"first.manifest", "second.manifest"})}, {"generatedFile", "out/generated.manifest"}}}};
    const auto actions = msvc::link_actions(toolchain, target);
    assert(actions.size() == 2 && actions[0].at("kind") == "link" && actions[1].at("kind") == "manifest");
    const auto& args = actions[0].at("arguments");
    assert(contains(args, "/IMPLIB:" + u8(root / "out/Shared.lib")));
    assert(contains(args, "/PDB:" + u8(root / "out/Shared.pdb")) && contains(args, "/DEF:" + u8(root / "Shared.def")));
    assert(contains(args, "/MANIFESTFILE:" + u8(root / "out/generated.manifest")));
    for (const char* name : {"Shared.dll", "Shared.lib", "Shared.exp", "Shared.pdb"})
        assert(contains(actions[0].at("outputs"), u8(root / "out" / name)));
    assert(contains(actions[0].at("inputs"), u8(root / "Shared.def")));
    assert(contains(actions[1].at("inputs"), u8(root / "first.manifest")) && contains(actions[1].at("inputs"), u8(root / "second.manifest")));
    assert(contains(actions[1].at("arguments"), "-outputresource:" + u8(root / "out/Shared.dll") + ";#2"));
    assert(actions[0].at("metadata").at("importLibraryDeclaration").at("importLibraryExplicit") == true);
    auto mismatch = target; mismatch["exp"] = "out/other.exp";
    bool rejected = false; try { msvc::link_actions(toolchain, mismatch); } catch (const internal::Failure&) { rejected = true; }
    assert(rejected);
    write(root / "main.cpp", "int main() { return 0; }\n");
    const Json cfg{{"name", "owned"}, {"cpp", 20}, {"safety", {{"mode", "legacy"}}},
        {"native", {{"kind", "app"}, {"sources", Json::array({"main.cpp"})}, {"msvc", {
            {"manifest", {{"mode", "mt"}, {"inputs", Json::array({"first.manifest"})}, {"generated-file", "out/app.manifest"}}},
            {"runtime-stage", {{"directory", "run-local"}, {"replace", false}}}}}}}};
    Options options; options.command = "build"; options.compiler = "msvc";
    const auto input = msvc::project_input(root, cfg, options, &toolchain);
    assert(input.at("target").at("manifest").at("generatedFile") == u8(root / "out/app.manifest"));
    assert(input.at("target").at("runtimeStage").at("directory") == u8(root / "run-local"));
    const auto plan = msvc::make_plan(root, input);
    assert(plan.at("actions").back().at("kind") == "manifest");
    assert(plan.at("runtimeStaging").at("enabled") == true);
    assert(plan.at("debugArtifacts").at("artifactsRead") == false);
    bool declared_pdb = false;
    for (const auto& artifact : plan.at("debugArtifacts").at("artifacts"))
        if (artifact.at("type") == "program-pdb") { declared_pdb = true; assert(artifact.at("state") == "declared"); }
    assert(declared_pdb);
    const auto check = msvc::make_plan(root, input, true);
    for (const auto& action : check.at("actions")) assert(action.at("kind") != "link" && action.at("kind") != "manifest");
}
