// SPDX-License-Identifier: Apache-2.0
#include <cx/analyzer.hpp>
#include <cassert>

int main() {
    using namespace cx::analyzer;
    Context context(Snapshot{.id=42});
    Json call={{"caller",1},{"callee",2},{"instruction",7},{"usesSummary",true},
        {"bodyCoverageComplete",false},{"allBoundariesPresent",false},
        {"mayRead",true},{"mayWrite",true},{"mayUnwind",true}};
    Json phi={{"predecessor",0},{"successor",2},{"destination",3},
        {"status",1},{"sourceTemp",nullptr},{"value",42}};
    Json load={{"slot",0},{"instruction",8},{"definitions",Json::array({2,5})}};
    context.import_report({{"factsSchema","cxc.lowir-facts.v1"},
        {"callEffectCoverage",Json::array({call})},
        {"functions",Json::array({Json{{"name","f"},{"symbol",1},
            {"phiIncomingConstants",Json::array({phi})},
            {"reachingDefinitions",{{"status","computed"},{"completed",true},{"rounds",3},{"loads",Json::array({load})}}}}})}},"program");
    const auto calls=context.query({{"kind","callEffectCoverage"},{"caller",1}});
    assert(calls.at("snapshot")==42 && calls.at("rows").size()==1);
    assert(calls.at("rows").at(0).at("bodyCoverageComplete")==false);
    const auto incoming=context.query({{"kind","phiIncomingConstants"},{"symbol",1}});
    assert(incoming.at("functions").size()==1);
    assert(incoming.at("functions").at(0).at("phiIncomingConstants").at(0).at("value")==42);
    const auto reaching=context.query({{"kind","memoryRegions"},{"symbol",1},{"definition",5}});
    assert(reaching.at("snapshot")==42);
    assert(reaching.at("functions").at(0).at("reachingDefinitions").at(0)==load);
    const auto stale=context.query({{"kind","phiIncomingConstants"},{"snapshot",41}});
    assert(stale.at("status")=="stale");
}
