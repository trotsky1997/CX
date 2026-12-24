// SPDX-License-Identifier: Apache-2.0
#include <cx/analyzer/lowir_range_query.hpp>
#include <cassert>
#include <stdexcept>
#include <utility>

using namespace cx::analyzer;
using Json = nlohmann::json;

int main() {
    const Json signed_row{{"temp", 4}, {"min", -3}, {"max", 12}};
    const Json interval{{"temp", 4}, {"lower", -3}, {"upper", 12}};
    const Json bits{{"temp", 4}, {"knownZero", 8}, {"knownOne", 0}};
    const Json branch{{"temp", 4}, {"instruction", 7}, {"min", 0}, {"max", 12}};
    const Json loop{{"temp", 4}, {"header", 2}, {"step", 1}};
    Json report{{"schema", "cxc.gpu-stage.v1"}, {"factsSchema", "cxc.lowir-facts.v1"},
        {"materialId", "unit-a"}, {"functions", Json::array({
            {{"name", "f"}, {"symbol", 11},
             {"signedRanges", Json::array({signed_row})},
             {"valueIntervals", Json::array({interval})},
             {"knownBits", Json::array({bits})},
             {"unsignedBranchRanges", Json::array({branch})},
             {"affineLoopBounds", Json::array({loop})}},
            {{"name", "f"}, {"symbol", 12}, {"signedRanges", Json::array({
                {{"temp", 4}, {"min", 100}, {"max", 101}}})}},
            {{"name", "g"}, {"symbol", 13}}
        })}};
    const auto selected = lowir_range_query(report, {{"symbol", 11}, {"temp", 4}});
    assert(selected.at("status") == "reported-subset");
    assert(selected.at("materialId") == "unit-a");
    assert(selected.at("functions").size() == 1);
    const auto& f = selected.at("functions").at(0);
    assert(f.at("signedRanges").at(0) == signed_row);
    assert(f.at("valueIntervals").at(0) == interval);
    assert(f.at("knownBits").at(0) == bits);
    assert(f.at("unsignedBranchRanges").at(0) == branch);
    assert(f.at("affineLoopBounds").at(0) == loop);
    assert(selected.at("typeCompatibilityInferred") == false);
    const auto names = lowir_range_query(report, {{"function", "f"}, {"temp", 4}});
    assert(names.at("functions").size() == 2);
    assert(names.at("functions").at(1).at("symbol") == 12);
    const auto missing = lowir_range_query(report, {{"symbol", 13}});
    assert(missing.at("status") == "unknown");
    assert(missing.at("functions").at(0).at("coverage").at("knownBits").at("status") == "absent");
    assert(lowir_range_query(report, {{"materialId", "unit-b"}}).at("functions").empty());
    assert(lowir_range_query(report, {{"temp", 99}}).at("status") == "unknown");
    const auto bounded = lowir_range_query(report, {{"symbol", 11}, {"maxRecords", 2}});
    assert(bounded.at("truncated") == true);
    assert(bounded.at("functions").at(0).at("knownBits").empty());
    report["functions"][0]["signedRanges"] = {{"status", "computed"},
        {"completed", false}, {"rows", Json::array({signed_row})}};
    const auto partial = lowir_range_query(report, {{"symbol", 11}, {"temp", 4}});
    assert(partial.at("functions").at(0).at("coverage").at("signedRanges").at("status") == "partial");
    assert(partial.at("functions").at(0).at("signedRanges").at(0) == signed_row);
    report["functions"][0]["signedRanges"] = {{"status", "unsupported"}};
    const auto unavailable = lowir_range_query(report, {{"symbol", 11}});
    assert(unavailable.at("functions").at(0).at("signedRanges").empty());
    assert(unavailable.at("functions").at(0).at("coverage").at("signedRanges").at("status") == "unavailable");
    const auto owned = lowir_range_query(report, {{"symbol", 12}});
    report = Json::object();
    assert(owned.at("functions").at(0).at("signedRanges").at(0).at("min") == 100);
    assert(lowir_range_query(report, Json::object()).at("status") == "unknown");
    bool rejected = false;
    try { lowir_range_query(report, {{"temp", -1}}); }
    catch (const std::invalid_argument&) { rejected = true; }
    assert(rejected);
}
