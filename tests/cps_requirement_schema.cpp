// SPDX-License-Identifier: Apache-2.0
#include "cps.hpp"
#include <cassert>

int main() {
    using namespace cx;
    using namespace cx::cps;
    const auto root = fs::absolute(Path("requirements-fixture")).lexically_normal();
    const Path descriptor = root / "share" / "cps" / "Sample.cps";
    const Json base{{"name", "Sample"}, {"cps_version", "0.15"}, {"prefix", u8(root)},
        {"components", {{"Core", {{"type", "interface"}}}}}};
    auto valid = base;
    valid["requires"] = {{"Runtime", {{"version", ">=1.0"}, {"components", Json::array({"api", "base"})},
                                        {"x_vendor", "preserved"}}},
                         {"Unconstrained", nullptr}, {"OptionalFields", {{"version", nullptr}, {"components", nullptr}}}};
    const auto parsed = parse_package(valid, descriptor);
    assert(parsed && parsed->requirements == valid["requires"] && parsed->raw == valid);
    auto no_requirements = base;
    no_requirements["requires"] = nullptr;
    const auto absent = parse_package(no_requirements, descriptor);
    assert(absent && absent->requirements == Json::object());

    for (const Json& invalid : {Json("bad"), Json(7), Json::array(),
        Json{{"version", 42}}, Json{{"components", "api"}},
        Json{{"components", Json::array({"api", 1})}},
        Json{{"components", Json::array({""})}}}) {
        auto bad = valid;
        bad["requires"]["Malformed"] = invalid;
        const auto rejected = parse_package(bad, descriptor);
        assert(!rejected && rejected.error().code == "invalid_package");
        assert(rejected.error().message.find("Malformed") != std::string::npos);
        assert(rejected.error().source == descriptor);
    }
    auto empty_name = valid;
    empty_name["requires"][""] = nullptr;
    assert(!parse_package(empty_name, descriptor));
}
