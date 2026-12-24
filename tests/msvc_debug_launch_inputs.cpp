// SPDX-License-Identifier: Apache-2.0
#include "../src/msvc_debug_launch_inputs.hpp"
#include <algorithm>
#include <cassert>
using namespace cx;
int main() {
    Temp arena; const auto root = fs::absolute(arena.dir).lexically_normal();
    const Json descriptor{{"format", "cx-msvc-toolchain/1"}, {"family", "msvc"}, {"host", "x64"}, {"target", "x64"},
        {"environment", {{"Path", "declared-base-path"}, {"FIXTURE_CHILD", "yes"}}}};
    const Json target{{"kind", "app"}, {"directory", u8(root)}, {"output", "out/owned.exe"},
        {"pdb", "out/owned.pdb"}, {"arguments", Json::array({"configured argument"})},
        {"runtimeDirectories", Json::array({"runtime"})}, {"runtimeFiles", Json::array()},
        {"runtimeStage", Json::object()}, {"environment", {{"FIXTURE_CHILD", "override"}}}};
    const auto configured = msvc::debug_launch_inputs(descriptor, target);
    assert(configured.at("arguments")[0] == "configured argument");
    assert(configured.at("program") == u8(root / "out/owned.exe") && configured.at("cwd") == u8(root));
    assert(configured.at("pdb") == u8(root / "out/owned.pdb") && configured.at("symbols").at("loaded") == false);
    assert(configured.at("request") == "launch" && configured.at("attachSupported") == false && configured.at("launched") == false);
    assert(configured.at("environment").at("FIXTURE_CHILD") == "override");
    assert(configured.at("environment").at("PATH").get<string>().starts_with(u8(root / "runtime") + ";"));
    const auto explicit_args = msvc::debug_launch_inputs(descriptor, target, {"explicit argument", "tail"});
    assert(explicit_args.at("arguments") == Json::array({"explicit argument", "tail"}));
    const auto launch = msvc::debug_launch_options(explicit_args);
    assert(launch.program == root / "out/owned.exe" && launch.directory == root && launch.stop_on_entry);
    assert(launch.arguments == Strings({"explicit argument", "tail"}));
    assert(std::find(launch.environment.begin(), launch.environment.end(), std::pair<string,string>{"FIXTURE_CHILD", "override"}) != launch.environment.end());
    auto library = target; library["kind"] = "shared";
    bool rejected = false; try { msvc::debug_launch_inputs(descriptor, library); } catch (const internal::Failure&) { rejected = true; }
    assert(rejected);
    auto foreign = descriptor; foreign["target"] = "arm64";
    rejected = false; try { msvc::debug_launch_inputs(foreign, target); } catch (const internal::Failure&) { rejected = true; }
    assert(rejected);
    auto attach = explicit_args; attach["request"] = "attach";
    rejected = false; try { msvc::debug_launch_options(attach); } catch (const internal::Failure&) { rejected = true; }
    assert(rejected);
}
