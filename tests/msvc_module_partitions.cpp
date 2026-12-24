// SPDX-License-Identifier: Apache-2.0
#include "msvc_module_partitions.hpp"

#include <cassert>
#include <string>

using cx::Json;
using cx::string;

int main() {
    // A primary interface exports a partition; a consumer requires the
    // partition IFC and gets a stable, configuration-scoped output name.
    Json modules = Json::array({
        Json{{"source", "math.cppm"}, {"module", "math"}, {"partition", nullptr},
             {"interface", true}, {"imports", Json::array()}},
        Json{{"source", "math-core.cppm"}, {"module", "math"}, {"partition", "core"},
             {"interface", true}, {"imports", Json::array({Json{{"resolved", "math"}}})}},
        Json{{"source", "app.cpp"}, {"module", "app"}, {"partition", nullptr},
             {"interface", false}, {"imports", Json::array({Json{{"resolved", "math:core"}}})}}
    });
    auto plan = cx::msvc::module_partition_plan(modules, "Debug-x64");
    assert(plan["diagnostics"].empty());
    assert(plan["units"].size() == 2); // consumer implementation has no IFC
    assert(plan["units"][0]["kind"] == "primary_interface");
    assert(plan["units"][1]["kind"] == "interface_partition");
    assert(plan["units"][1]["requiredIfc"].size() == 1);
    assert(plan["units"][1]["requiredIfc"][0] == plan["units"][0]["ifc"]);
    assert(plan["units"][0]["ifc"].get<std::string>().find("Debug_x2D_x64") != std::string::npos);

    auto release = cx::msvc::module_partition_plan(modules, "Release-x64");
    assert(release["units"][0]["ifc"] != plan["units"][0]["ifc"]);

    Json implementation_partition = Json::array({
        Json{{"source", "m.cppm"}, {"module", "m"}, {"partition", nullptr},
             {"interface", true}, {"imports", Json::array()}},
        Json{{"source", "m-detail.cpp"}, {"module", "m"}, {"partition", "detail"},
             {"interface", false}, {"imports", Json::array()}}
    });
    auto implementation_plan = cx::msvc::module_partition_plan(implementation_partition, "Debug");
    assert(implementation_plan["units"].size() == 2);
    assert(implementation_plan["units"][1]["kind"] == "implementation_partition");

    Json missing = Json::array({
        Json{{"source", "x.cppm"}, {"module", "x"}, {"partition", nullptr},
             {"interface", true}, {"imports", Json::array({Json{{"resolved", "absent"}}})}}
    });
    auto missing_plan = cx::msvc::module_partition_plan(missing, "Debug");
    assert(missing_plan["diagnostics"].size() == 1);
    assert(missing_plan["diagnostics"][0]["code"] == "missing_module_provider");

    Json duplicate = Json::array({
        Json{{"source", "a.cppm"}, {"module", "a"}, {"partition", nullptr}, {"interface", true}},
        Json{{"source", "a2.cppm"}, {"module", "a"}, {"partition", nullptr}, {"interface", true}}
    });
    auto duplicate_plan = cx::msvc::module_partition_plan(duplicate, "Debug");
    assert(duplicate_plan["diagnostics"].size() == 2);
    assert(duplicate_plan["diagnostics"][0]["code"] == "duplicate_module_provider");
    return 0;
}
