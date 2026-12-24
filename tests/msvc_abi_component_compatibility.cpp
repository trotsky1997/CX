// SPDX-License-Identifier: Apache-2.0
#include "msvc_abi_component_compatibility.hpp"

#include <cassert>

namespace {
using namespace cx;
using cps::NativeAbiStatus;

Json profile(const char* runtime = "MD", const char* family = "msvc") {
    return Json{{"format", "cx-msvc-abi/1"},
                {"abi", {{"target", "x64"}, {"family", family},
                         {"toolsetVersion", "v143"}, {"runtime", runtime},
                         {"debug", std::string(runtime) == "MDd" || std::string(runtime) == "MTd"}}}};
}

Json archive(const char* crt = "MD", const char* role = "static",
             const char* architecture = "x86_64", const char* config = "release") {
    return Json{{"type", "archive"},
                {"x_cx_native_abi", {{"architecture", architecture}, {"abi", "msvc"},
                                     {"crt", crt}, {"configuration", config},
                                     {"role", role}, {"toolset", "v143"}}}};
}

NativeAbiStatus status(const Json& component, const Json& consumer,
                       const char* config = "release", const char* role = "static",
                       const char* abi = "") {
    return msvc::native_abi_compatibility(component, consumer, config, role, abi).status;
}
} // namespace

// Source-only test entry point for the project's test runner.
void test_msvc_abi_component_compatibility() {
    using namespace cx;
    using cps::NativeAbiStatus;
    const auto release = profile();
    assert(status(archive(), release) == NativeAbiStatus::compatible);
    assert(status(archive("MDd"), release) == NativeAbiStatus::incompatible);
    assert(status(archive("MT"), release) == NativeAbiStatus::incompatible);
    assert(status(archive("MTd"), release) == NativeAbiStatus::incompatible);
    assert(status(archive("MDd", "static", "x64", "debug"), profile("MDd"), "debug")
           == NativeAbiStatus::compatible);
    assert(status(archive("MTd", "static", "x64", "debug"), profile("MTd"), "debug")
           == NativeAbiStatus::compatible);
    assert(status(archive("MD", "static", "arm64"), release) == NativeAbiStatus::incompatible);
    assert(status(archive("MD", "static", "x64", "debug"), release) == NativeAbiStatus::incompatible);

    const Json interface = {{"type", "interface"}};
    assert(status(interface, Json::object()) == NativeAbiStatus::compatible);
    const auto import = archive("MD", "import");
    assert(status(import, release, "release", "import") == NativeAbiStatus::compatible);
    assert(status(import, release) == NativeAbiStatus::incompatible);
    assert(status(Json{{"type", "archive"}}, release) == NativeAbiStatus::unknown);

    auto missing = archive();
    missing["x_cx_native_abi"].erase("crt");
    assert(status(missing, release) == NativeAbiStatus::unknown);
    auto incomplete = release;
    incomplete["abi"].erase("target");
    assert(status(archive(), incomplete) == NativeAbiStatus::unknown);
    incomplete = release;
    incomplete["abi"]["debug"] = true;
    assert(status(archive(), incomplete) == NativeAbiStatus::unknown);
    assert(status(archive(), profile("MD", "clang-cl")) == NativeAbiStatus::unknown);
    assert(status(archive(), profile("MD", "cxc-msvc")) == NativeAbiStatus::unknown);
    assert(status(archive(), profile("MD", "clang-cl"), "release", "static", "msvc")
           == NativeAbiStatus::compatible);
    assert(status(archive(), profile("MD", "cxc-msvc"), "release", "static", "msvc")
           == NativeAbiStatus::compatible);
    assert(status(archive(), release, "release", "static", "itanium") == NativeAbiStatus::unknown);

    const auto selection = msvc::select_native_abi(
        {archive("MT"), Json{{"type", "archive"}}, archive()}, release, "release", "static");
    assert(selection.status == NativeAbiStatus::compatible);
    assert(selection.index && *selection.index == 2);
    const auto unknown = msvc::select_native_abi(
        {archive("MT"), Json{{"type", "archive"}}}, release, "release", "static");
    assert(unknown.status == NativeAbiStatus::unknown && !unknown.index);
}

int main() {
    test_msvc_abi_component_compatibility();
    const auto report=cx::msvc::native_abi_component_report({archive("MT"),archive()},profile(),"release","static");
    assert(report.at("status")=="compatible" && report.at("selectedIndex")==1);
    assert(report.at("candidates").at(0).at("status")=="incompatible");
    const auto early=cx::msvc::native_abi_component_report({archive(),archive("MT")},profile(),"release","static");
    assert(early.at("selectedIndex")==0 && early.at("candidates").size()==1);
}
