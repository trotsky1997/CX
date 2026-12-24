// SPDX-License-Identifier: Apache-2.0
#include <cx/analyzer/memory_region_query.hpp>
#include <cassert>
#include <stdexcept>

using namespace cx::analyzer;
using Json = nlohmann::json;

int main() {
    const Json loads = Json::array({
        {{"slot", 0}, {"instruction", 8}, {"definitions", Json::array({2, 5})}},
        {{"slot", 1}, {"instruction", 9}, {"definitions", Json::array({5, 7})}},
        {{"slot", 0}, {"instruction", 11}, {"definitions", Json::array()}},
        {{"slot", 2}, {"instruction", 12}, {"definitions", Json::array({0})}}
    });
    const Json stage{{"status", "computed"}, {"completed", true},
                     {"rounds", 3}, {"loads", loads}};
    const Json function{{"name", "f"}, {"symbol", 4}, {"reachingDefinitions", stage},
        {"localMemoryRanges", {{"status", "computed"}, {"completed", true},
            {"ranges", Json::array({{{"slot", 0}, {"instruction", 8}}})}}}};
    const Json other{{"name", "f"}, {"symbol", 5}, {"reachingDefinitions", stage}};
    Json report{{"factsSchema", "cxc.lowir-facts.v1"}, {"materialId", "build-a"},
                {"functions", Json::array({function, other})}};
    MemoryRegionQuery query(report);
    report["materialId"] = "build-b";
    report["functions"] = Json::array();

    const auto all = query.query();
    assert(all.at("status") == "reported-subset");
    assert(all.at("functions").size() == 2);
    assert(all.at("functions")[0].at("reachingDefinitions") == loads);
    assert(all.at("coverage")[0].at("reachingDefinitions") == "computed");
    assert(all.at("functions")[0].at("materialId") == "build-a");
    assert(all.at("functions")[0].at("symbol") == 4);
    assert(all.at("provesNoAlias") == false);

    const auto source = query.query({{"materialId", "build-a"}, {"function", "f"},
                                     {"symbol", 4}, {"definition", 5}});
    assert(source.at("functions").size() == 1);
    assert(source.at("functions")[0].at("reachingDefinitions") == Json::array({loads[0], loads[1]}));
    assert(source.at("functions")[0].at("localMemoryRanges").empty());

    const auto conjunction = query.query({{"symbol", 4}, {"instruction", 8},
                                           {"slot", 0}, {"definition", 2}});
    assert(conjunction.at("functions")[0].at("reachingDefinitions") == Json::array({loads[0]}));
    assert(query.query({{"symbol", 4}, {"instruction", 8}, {"definition", 8}})
               .at("functions")[0].at("reachingDefinitions").empty());
    assert(query.query({{"symbol", 4}, {"instruction", 8}, {"slot", 1}, {"definition", 5}})
               .at("functions")[0].at("reachingDefinitions").empty());
    assert(query.query({{"symbol", 4}, {"definition", 0}})
               .at("functions")[0].at("reachingDefinitions") == Json::array({loads[3]}));
    assert(query.query({{"symbol", 4}, {"definition", 99}})
               .at("functions")[0].at("reachingDefinitions").empty());
    assert(query.query({{"materialId", "build-b"}}).at("status") == "unknown");
    assert(query.query({{"symbol", 99}}).at("functions").empty());
    assert(query.query({{"symbol", 5}, {"definition", 5}})
               .at("functions")[0].at("symbol") == 5);

    for (const Json& invalid : Json::array({-1, 1.5, "5", nullptr, true})) {
        bool rejected = false;
        try { query.query({{"definition", invalid}}); }
        catch (const std::invalid_argument&) { rejected = true; }
        assert(rejected);
    }

    Json failed = stage;
    failed["status"] = "failed";
    Json partial = stage;
    partial["completed"] = false;
    Json incomplete = stage;
    incomplete.erase("completed");
    Json malformed = stage;
    malformed["loads"] = nullptr;
    const Json stages_report{{"factsSchema", "cxc.lowir-facts.v1"}, {"materialId", "build-c"},
        {"functions", Json::array({
            {{"name", "absent"}, {"symbol", 1}},
            {{"name", "failed"}, {"symbol", 2}, {"reachingDefinitions", failed}},
            {{"name", "partial"}, {"symbol", 3}, {"reachingDefinitions", partial}},
            {{"name", "incomplete"}, {"symbol", 4}, {"reachingDefinitions", incomplete}},
            {{"name", "malformed"}, {"symbol", 5}, {"reachingDefinitions", malformed}},
            {{"name", "array"}, {"symbol", 6}, {"reachingDefinitions", loads}}
        })}};
    const auto stages = memory_region_query(stages_report, Json::object());
    const char* expected[] = {"absent", "unavailable", "unavailable", "unavailable", "unsupported", "unsupported"};
    for (std::size_t i = 0; i < 6; ++i) {
        assert(stages.at("functions")[i].at("reachingDefinitions").empty());
        assert(stages.at("coverage")[i].at("reachingDefinitions") == expected[i]);
    }

    Json identities = stage;
    identities["loads"] = Json::array({
        {{"slot", 0}, {"instruction", 1}},
        {{"slot", 0}, {"instruction", 2}, {"definitions", Json::array({nullptr, false, "0"})}},
        {{"slot", 0}, {"instruction", 3}, {"definitions", Json::array({0})}}
    });
    Json scoped{{"schema", "cxc.lowir-facts.v1"}, {"materialId", "build-d"},
                {"functions", Json::array({{{"name", "g"}, {"symbol", 4},
                    {"reachingDefinitions", identities},
                    {"pointerOrigins", {{"status", "computed"}, {"completed", true},
                        {"dereferences", Json::array({{{"instruction", 0}, {"temporary", 0}}})}}}}})}};
    const auto zero = memory_region_query(scoped, {{"materialId", "build-d"}, {"definition", 0}});
    assert(zero.at("functions")[0].at("reachingDefinitions") == Json::array({identities["loads"][2]}));
    assert(zero.at("functions")[0].at("pointerOrigins").empty());
    assert(memory_region_query(scoped, {{"materialId", "build-a"}, {"definition", 0}})
               .at("functions").empty());
}
