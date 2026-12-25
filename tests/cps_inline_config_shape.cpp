// SPDX-License-Identifier: Apache-2.0
#include "cps.hpp"
#include <cassert>

int main() {
    using namespace cx;
    using namespace cx::cps;
    const Path path = "fixture/Package.cps";
    const Json descriptor = {
        {"name", "Package"}, {"cps_version", "0.15"}, {"cps_path", "@prefix@/fixture"},
        {"components", {
            {"core", {{"type", "interface"}, {"configurations", {
                {"Debug", {{"requires", Json::array({"base"})}}},
                {"Release", {{"requires", Json::array()}}}
            }}}},
            {"unknown", {{"type", "future-kind"}, {"configurations", "preserved-as-raw"}}}
        }},
        {"configurations", Json::array({"Debug", "Release"})}
    };
    const auto parsed = parse_package(descriptor, path);
    assert(parsed && parsed->raw == descriptor && !parsed->components.contains("unknown"));
    const auto debug = select_component(*parsed, "core", {}, "Debug");
    const auto release = select_component(*parsed, "core", {}, "Release");
    assert(debug && release);
    assert(debug->attributes["type"] == "interface" && debug->attributes["requires"] == Json::array({"base"}));
    assert(release->attributes["type"] == "interface" && release->attributes["requires"].empty());

    auto reject = [&](const Json& config_map) {
        auto broken = descriptor;
        broken["components"]["core"]["configurations"] = config_map;
        const auto bad = parse_package(broken, path);
        assert(!bad && bad.error().code == "invalid_component");
        assert(bad.error().source == path && bad.error().message.find("core") != string::npos);
    };
    reject(nullptr);
    reject(Json::array());
    reject(Json{{"", Json::object()}});
    reject(Json{{"Release", Json::array()}});
    reject(Json{{"Release", {{"type", "archive"}, {"location", "some.a"}}}});
    reject(Json{{"Release", {{"type", "interface"}}}});
    reject(Json{{"Release", {{"type", nullptr}}}});

    auto manual = *parsed;
    manual.components["core"]["configurations"]["Release"]["type"] = "archive";
    const auto invalid_selection = select_component(manual, "core", {}, "Release");
    assert(!invalid_selection && invalid_selection.error().code == "invalid-configuration");
}
