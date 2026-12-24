// SPDX-License-Identifier: Apache-2.0
#include <cx/analyzer/memory_region_query.hpp>
#include <cassert>
#include <stdexcept>

using namespace cx::analyzer;
using Json = nlohmann::json;

int main() {
    Json function{
        {"name", "f"}, {"symbol", 4},
        {"localMemoryRanges", {{"status", "computed"}, {"completed", true},
            {"ranges", Json::array({{{"slot", 0}, {"instruction", 2}, {"minimumOffset", -4}, {"maximumOffset", 8}},
                                    {{"slot", 1}, {"instruction", 3}}})}}},
        {"localStoreLiveness", {{"status", "computed"}, {"completed", true},
            {"stores", Json::array({{{"slot", 0}, {"instruction", 2}, {"live", nullptr}}})}}},
        {"adjacentSlotOverlaps", Json::array({{{"slot", 0}, {"otherSlot", 1}}})},
        {"localAliasPairs", {{"status", "unsupported"}, {"completed", false},
            {"pairs", Json::array({{{"slot", 0}}})}}},
        {"pointerOrigins", {{"status", "computed"}, {"completed", true},
            {"dereferences", Json::array({{{"instruction", 2}, {"temporary", 7}, {"kind", "unknown"},
                {"source", "main.cpp"}, {"line", 3}, {"column", 5}}})}}}
    };
    Json report{{"factsSchema", "cxc.lowir-facts.v1"}, {"materialId", "build-a"},
        {"functions", Json::array({function, {{"name", "f"}, {"symbol", 5}}})}};
    MemoryRegionQuery query(report);
    report["functions"] = Json::array();
    const auto all = query.query();
    assert(all.at("functions").size() == 2);
    assert(all.at("functions")[0]["localMemoryRanges"].size() == 2);
    assert(all.at("functions")[0]["localStoreLiveness"][0]["live"].is_null());
    assert(all.at("functions")[0]["adjacentSlotOverlaps"][0]["otherSlot"] == 1);
    assert(all.at("functions")[0]["localAliasPairs"].empty());
    assert(all.at("coverage")[0]["localAliasPairs"] == "unavailable");
    assert(all.at("coverage")[1]["pointerOrigins"] == "absent");
    const auto slot = query.query({{"materialId", "build-a"}, {"symbol", 4}, {"slot", 0}, {"instruction", 2}});
    assert(slot.at("functions").size() == 1);
    assert(slot.at("functions")[0]["localMemoryRanges"].size() == 1);
    assert(slot.at("functions")[0]["localMemoryRanges"][0]["minimumOffset"] == -4);
    assert(slot.at("functions")[0]["pointerOrigins"].empty());
    const auto pointer = query.query({{"temporary", 7}});
    assert(pointer.at("functions")[0]["pointerOrigins"][0]["kind"] == "unknown");
    assert(pointer.at("functions")[0]["pointerOrigins"][0]["source"] == "main.cpp");
    assert(query.query({{"materialId", "other"}}).at("status") == "unknown");
    assert(query.query({{"symbol", 99}}).at("status") == "unknown");
    assert(memory_region_query(Json::object(), Json::object()).at("status") == "unknown");
    bool rejected = false;
    try { query.query({{"slot", -1}}); }
    catch (const std::invalid_argument&) { rejected = true; }
    assert(rejected);
}
