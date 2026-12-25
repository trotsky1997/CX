// SPDX-License-Identifier: Apache-2.0
#include "cps.hpp"
#include <cassert>

int main() {
    using namespace cx;
    using namespace cx::cps;
    const Path path = "fixture/Package.cps";
    const Json descriptor = {
        {"name", "Package"}, {"cps_version", "0.15"}, {"cps_path", "@prefix@/fixture"},
        {"components", {{"core", {{"type", "interface"}}}, {"extra", {{"type", "interface"}}}}},
        {"configurations", Json::array({"Release", "Debug"})},
        {"default_components", Json::array({"extra", "core"})}
    };
    const auto parsed = parse_package(descriptor, path);
    assert(parsed && parsed->raw == descriptor);
    assert(parsed->configurations == (Strings{"Release", "Debug"}));
    assert(parsed->default_components == (Strings{"extra", "core"}));
    auto absent = descriptor;
    absent["configurations"] = nullptr;
    absent["default_components"] = Json::array();
    const auto neutral = parse_package(absent, path);
    assert(neutral && neutral->configurations.empty() && neutral->default_components.empty());
    for (const char* key : {"default_components", "configurations"}) {
        const Json duplicate = key == std::string_view("default_components")
            ? Json::array({"core", "core"}) : Json::array({"Debug", "Debug"});
        for (const Json& bad : {duplicate, Json::array({""}), Json::array({42}), Json("bad")}) {
            auto broken = descriptor;
            broken[key] = bad;
            const auto result = parse_package(broken, path);
            assert(!result && result.error().code == "invalid_package");
            assert(result.error().message.find(key) != string::npos);
            assert(result.error().source == path);
        }
    }
}
