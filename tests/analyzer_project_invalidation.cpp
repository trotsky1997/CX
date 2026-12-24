// SPDX-License-Identifier: Apache-2.0
// In-memory collection fixtures. No compiler or filesystem access is required.
#include "../src/analyzer_project_invalidation.hpp"
#include <cassert>

using namespace cx;

int main() {
    const auto root = path("/project");
    Json context{{"package", "example"}, {"target", "host"}, {"profile", "debug"},
        {"inputMaterials", Json::array({{{"path", "cx.toml"}, {"state", "file"}, {"text", "manifest"}}})}};
    Json first{{"source", "src/main.cpp"}, {"compilerSource", "src/main.cpp"},
        {"directory", "."}, {"package", "example"}, {"dependencyCoverage", "complete"},
        {"observedInputs", Json::array({{{"path", "include/shared.hpp"}}})}};
    Json second = first;
    second["source"] = "src/other.cpp";
    second["compilerSource"] = "src/other.cpp";
    Json third = first;
    third["source"] = "src/isolated.cpp";
    third["compilerSource"] = "src/isolated.cpp";
    third["observedInputs"] = Json::array();
    Json collection{{"context", context}, {"units", Json::array({first, second, third})}};
    auto changes = [](const string& name) {
        return Json::array({{{"path", name}, {"reason", "input-changed"}}});
    };

    auto plan = analyzer_project_invalidation(root, collection, changes("include/./shared.hpp"));
    assert(plan.at("fullRefresh") == false);
    assert(plan.at("affectedUnits").size() == 2);
    for (const auto& unit : plan.at("affectedUnits")) {
        assert(unit.at("index").get<std::size_t>() < 2);
        assert(unit.at("reasonPath").size() == 2);
        assert(unit.at("reasonPath")[0].at("kind") == "material");
        assert(unit.at("reasonPath")[1].at("kind") == "translation");
    }
    plan = analyzer_project_invalidation(root, collection, changes("src/isolated.cpp"));
    assert(plan.at("fullRefresh") == false);
    assert(plan.at("affectedUnits").size() == 1);
    assert(plan.at("affectedUnits")[0].at("index") == 2);

    plan = analyzer_project_invalidation(root, collection, changes("cx.toml"));
    assert(plan.at("fullRefresh") == false);
    assert(plan.at("affectedUnits").size() == 3);

    auto generated = collection;
    generated["units"][0]["compilerSource"] = "generated/main.cpp";
    plan = analyzer_project_invalidation(root, generated, changes("generated/main.cpp"));
    assert(plan.at("fullRefresh") == false);
    assert(plan.at("affectedUnits").size() == 1);

    auto incomplete = collection;
    incomplete["units"][0].erase("dependencyCoverage");
    plan = analyzer_project_invalidation(root, incomplete, changes("include/shared.hpp"));
    assert(plan.at("fullRefresh") == true);
    assert(!plan.at("reasons").empty());
    assert(plan.at("affectedUnits").empty());

    plan = analyzer_project_invalidation(root, collection, changes("unknown.hpp"));
    assert(plan.at("fullRefresh") == true);
    plan = analyzer_project_invalidation(root, collection, Json::array({{{"reason", "input-materials-are-unavailable"}}}));
    assert(plan.at("fullRefresh") == true);
    plan = analyzer_project_invalidation(root, collection, Json::array());
    assert(plan.at("fullRefresh") == false && plan.at("affectedUnits").empty());
    plan = analyzer_project_invalidation(root, Json::object(), changes("cx.toml"));
    assert(plan.at("fullRefresh") == true);
}
