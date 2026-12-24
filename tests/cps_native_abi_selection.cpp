// SPDX-License-Identifier: Apache-2.0
#include "cps_native_abi_selection.hpp"
#include <cassert>
using namespace cx;
using namespace cx::cps;

int main() {
    const Json component = Json::parse(R"({
      "type":"archive", "location":"@prefix@/lib/demo.lib",
      "x_cx_native_abi":{"architecture":"AMD64","abi":"msvc","crt":"/MDd",
        "configuration":"Debug","role":"static","toolset":"v143"}
    })");
    const Json target = Json::parse(R"({
      "architecture":"x86_64","abi":"MSVC","crt":"MDd",
      "configuration":"Debug","role":"static","toolset":"v143"
    })");
    auto status = [&](const Json& c, const Json& t) { return native_abi_compatibility(c,t).status; };
    assert(status(component,target)==NativeAbiStatus::compatible);
    auto changed = component;
    changed["x_cx_native_abi"]["architecture"]="arm64";
    assert(status(changed,target)==NativeAbiStatus::incompatible);
    changed=component;
    changed["x_cx_native_abi"]["abi"]="itanium";
    assert(status(changed,target)==NativeAbiStatus::incompatible);
    changed=component;
    changed["x_cx_native_abi"]["crt"]="/MTd";
    assert(status(changed,target)==NativeAbiStatus::incompatible);
    changed=component;
    changed["x_cx_native_abi"]["configuration"]="Release";
    assert(status(changed,target)==NativeAbiStatus::incompatible);
    changed=component;
    changed["x_cx_native_abi"]["toolset"]="v142";
    assert(status(changed,target)==NativeAbiStatus::incompatible);
    changed=component;
    changed["x_cx_native_abi"].erase("toolset");
    assert(status(changed,target)==NativeAbiStatus::compatible);
    auto incomplete_target=target;
    incomplete_target.erase("toolset");
    assert(status(component,incomplete_target)==NativeAbiStatus::unknown);
    changed=component;
    changed["x_cx_native_abi"].erase("architecture");
    assert(status(changed,target)==NativeAbiStatus::unknown);
    changed["x_cx_native_abi"]["crt"]="/MTd";
    assert(status(changed,target)==NativeAbiStatus::incompatible);
    const Json absent=Json::parse(R"({"type":"archive","location":"@prefix@/lib/demo.lib"})");
    assert(status(absent,target)==NativeAbiStatus::unknown);
    const Json interface=Json::parse(R"({"type":"interface","includes":["@prefix@/include"]})");
    assert(status(interface,Json(nullptr))==NativeAbiStatus::compatible);
    auto import=component;
    import["x_cx_native_abi"]["role"]="import";
    auto import_target=target;
    import_target["role"]="import";
    assert(status(import,import_target)==NativeAbiStatus::compatible);
    assert(status(import,target)==NativeAbiStatus::incompatible);
    auto shared=component;
    shared["type"]="dylib";
    shared["x_cx_native_abi"]["role"]="shared";
    auto shared_target=target;
    shared_target["role"]="shared";
    assert(status(shared,shared_target)==NativeAbiStatus::compatible);
    shared["x_cx_native_abi"]["role"]="static";
    assert(status(shared,target)==NativeAbiStatus::incompatible);
    const auto selected=select_native_abi({absent,import,component},target);
    assert(selected.status==NativeAbiStatus::compatible && selected.index==2);
    assert(selected.candidates.size()==3);
    const auto unresolved=select_native_abi({absent,import},target);
    assert(unresolved.status==NativeAbiStatus::unknown && !unresolved.index);
    const auto rejected=select_native_abi({import},target);
    assert(rejected.status==NativeAbiStatus::incompatible && !rejected.index);
    assert(select_native_abi({},target).status==NativeAbiStatus::unknown);
    auto release=component;
    auto release_target=target;
    release["x_cx_native_abi"]["crt"]="/MT";
    release["x_cx_native_abi"]["configuration"]="Release";
    release_target["crt"]="MT";
    release_target["configuration"]="Release";
    assert(status(release,release_target)==NativeAbiStatus::compatible);
    release_target["configuration"]="Debug";
    assert(status(release,release_target)==NativeAbiStatus::incompatible);
    // Configuration and CRT remain independent actual build choices.
    auto explicit_runtime=component,explicit_target=target;
    explicit_runtime["x_cx_native_abi"]["configuration"]="dev";
    explicit_runtime["x_cx_native_abi"]["crt"]="MD";
    explicit_target["configuration"]="Debug"; explicit_target["crt"]="MD";
    assert(status(explicit_runtime,explicit_target)==NativeAbiStatus::compatible);
}
