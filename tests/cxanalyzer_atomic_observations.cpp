// SPDX-License-Identifier: Apache-2.0
#include <cx/analyzer/atomic_observations.hpp>
#include <cassert>
#include <stdexcept>
using namespace cx::analyzer;
using Json = nlohmann::json;

int main() {
    const Json load{{"instruction", 3}, {"opcode", "atomic_load"},
        {"order", "acquire"}, {"effect", "read"}};
    const Json store{{"instruction", 8}, {"opcode", "atomic_store"},
        {"order", "release"}, {"effect", "write"}};
    Json report{{"schema", "cxc.gpu-stage.v1"}, {"factsSchema", "cxc.lowir-facts.v1"},
        {"materialId", "unit-a"}, {"functions", Json::array({
            {{"name", "f"}, {"symbol", 11}, {"atomicOrders", Json::array({load, store})}},
            {{"name", "f"}, {"symbol", 12}, {"atomicOrders", Json::array()}},
            {{"name", "g"}, {"symbol", 13}},
            {{"name", "h"}, {"symbol", 14}, {"atomicOrders", {{"status", "unsupported"}}}}
        })}, {"interproceduralEffects", {
            {"scope", "program-local-direct-definitions"}, {"identity", "lowir-symbol-id"},
            {"bodyCoverageComplete", false}, {"functions", Json::array({
                {{"symbol", 11}, {"effects", {{"mayHaveAtomicOperations", true}}}},
                {{"symbol", 12}, {"effects", {{"mayHaveAtomicOperations", false}}}}
            })}
        }}};
    const auto all = atomic_observations(report, Json::object());
    assert(all.at("status") == "reported-subset");
    assert(all.at("functions").size() == 4);
    assert(all.at("functions")[0].at("materialId") == "unit-a");
    assert(all.at("functions")[0].at("observations")[0] == load);
    assert(all.at("functions")[0].at("mayHaveAtomicOperations") == true);
    assert(all.at("functions")[1].at("mayHaveAtomicOperations") == false);
    assert(all.at("functions")[2].at("mayHaveAtomicOperations").is_null());
    assert(all.at("coverage")[1].at("atomicOrders") == "reported");
    assert(all.at("coverage")[2].at("atomicOrders") == "absent");
    assert(all.at("coverage")[3].at("atomicOrders") == "unavailable");
    assert(all.at("synchronizationContext") == "unknown");
    assert(all.at("provesDataRace") == false && all.at("provesRaceFreedom") == false);
    const auto selected = atomic_observations(report, {{"function", "f"}, {"symbol", 11},
        {"materialId", "unit-a"}, {"order", "release"}});
    assert(selected.at("functions").size() == 1);
    assert(selected.at("functions")[0].at("observations") == Json::array({store}));
    assert(atomic_observations(report, {{"symbol", 99}}).at("status") == "unknown");
    assert(atomic_observations(report, {{"materialId", "unit-b"}}).at("functions").empty());
    report.erase("interproceduralEffects");
    report["functions"][0]["atomicOrders"] = {{"status", "computed"},
        {"completed", false}, {"rows", Json::array({load})}};
    const auto partial = atomic_observations(report, {{"symbol", 11}});
    assert(partial.at("coverage")[0].at("atomicOrders") == "unavailable");
    assert(partial.at("functions")[0].at("observations").empty());
    assert(partial.at("effectCoverage") == "unknown");
    report["functions"][0]["atomicOrders"]["completed"] = true;
    assert(atomic_observations(report, {{"instruction", 3}}).at("functions")[0].at("observations")[0] == load);
    assert(atomic_observations(Json::object(), Json::object()).at("status") == "unknown");
    bool rejected = false;
    try { atomic_observations(report, {{"symbol", -1}}); }
    catch (const std::invalid_argument&) { rejected = true; }
    assert(rejected);
}
