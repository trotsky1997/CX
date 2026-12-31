// SPDX-License-Identifier: Apache-2.0
#include "service.hpp"
#include <iostream>
#include <cassert>
#include <sstream>

int main() {
    using namespace cx;
    Temp temporary;
    const auto unit = [](const char* group, const char* label, const char* source) {
        Json report = {{"group", group}, {"package", "workspace-package"}, {"label", label},
            {"module", ""}, {"key", group}, {"imports", Json::array()},
            {"microseconds", 0}, {"cached", true}, {"reason", "unchanged"}};
        if (source) report["source"] = source;
        return report;
    };
    const auto alpha = u8(temporary.dir / "alpha/generated.cpp");
    const auto beta = u8(temporary.dir / "beta/generated.cpp");
    const Json report = {{"compiler", Json::object()}, {"plan", {{"target", "linux"}}},
        {"units", Json::array({unit("alpha", "generated.cpp", alpha.c_str()),
                               unit("beta", "generated.cpp", beta.c_str()),
                               unit("legacy", "legacy.cpp", nullptr)})}};
    // One recorded report, no measured compilation or baseline.
    save_snapshot(temporary.dir, "build", report);
    auto explain = [&](const string& selector) {
        Options options;
        options.arg = "rebuild"; options.label = selector; options.json = true;
        std::ostringstream output;
        auto* previous = std::cout.rdbuf(output.rdbuf());
        try { explain_build(temporary.dir, options); }
        catch (...) { std::cout.rdbuf(previous); throw; }
        std::cout.rdbuf(previous);
        Strings result;
        const auto parsed = Json::parse(output.str());
        for (const auto& u : parsed.at("units")) result.push_back(u.at("id").get<string>());
        return result;
    };
    assert(explain("alpha/generated.cpp") == Strings({"alpha/generated.cpp"}));
    assert(explain(beta) == Strings({"beta/generated.cpp"}));
    assert(explain("alpha") == Strings({"alpha/generated.cpp"}));
    assert(explain("generated") == Strings({"alpha/generated.cpp", "beta/generated.cpp"}));
    assert(explain("workspace-package") ==
           Strings({"alpha/generated.cpp", "beta/generated.cpp", "legacy/legacy.cpp"}));
    assert(explain("legacy.cpp") == Strings({"legacy/legacy.cpp"}));
    bool rejected = false;
    try { (void)explain("absent/generated.cpp"); }
    catch (const std::exception& error) {
        rejected = string(error.what()).contains("no recorded units match");
    }
    assert(rejected);
}
