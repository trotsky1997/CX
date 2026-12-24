// SPDX-License-Identifier: Apache-2.0
#include <cx/analyzer/atomic_candidates_query.hpp>
#include <cassert>
#include <stdexcept>

using Json = nlohmann::json;
using cx::analyzer::atomic_candidates_query;

// Bounded, source-only fixtures. Each function owns its instruction IDs.
int main() {
    {
        using nlohmann::json;
        const auto mixed=json{{"atomicInstruction",7},{"plainInstruction",12},{"atomicOpcode",9},
            {"atomicOrder",1},{"atomicEffect",1},{"plainAccess",0},{"storageKind",1},{"storageId",8}};
        const auto release=json{{"release",2},{"acquire",4},{"storageKind",1},{"storageId",8}};
        const auto program=json{{"factsSchema","cxc.lowir-facts.v1"},{"functions",json::array({
            json{{"name","worker"},{"symbol",3},
                {"releaseAcquireCandidates",{{"advisory",true},{"pairs",json::array({release})}}},
                {"mixedAtomicAccesses",{{"advisory",true},{"pairs",json::array({mixed})}}},
                {"atomicOrders",json::array()}}})}};
        const auto selected=cx::analyzer::atomic_candidates_query(program,{{"instruction",12},{"order",1}});
        assert(selected.at("functions").at(0).at("mixedAtomicAccesses").size()==1);
        assert(selected.at("provesDataRace")==false);
        const auto observed=cx::analyzer::atomic_candidates_query(program,{{"instruction",4},{"storageOrigin",{{"kind",1},{"id",8}}}});
        assert(observed.at("functions").at(0).at("releaseAcquireCandidates").size()==1);
    }
    const Json report = Json::parse(R"({
      "factsSchema":"cxc.lowir-facts.v1", "materialId":"m1",
      "functions":[
        {"name":"publish","symbol":11,
         "atomicOrders":[{"instruction":4,"opcode":"store","order":"release","storageOrigin":{"symbol":31}}],
         "releaseAcquireCandidates":{"status":"computed","truncated":true,"candidates":[
           {"releaseInstruction":4,"acquireInstruction":8,"storageOrigin":{"symbol":31}},
           {"releaseInstruction":5,"acquireInstruction":9,"storageOrigin":{"symbol":32}}]}},
        {"name":"other","symbol":12,
         "atomicOrders":[{"instruction":4,"order":"relaxed"}],
         "releaseAcquireCandidates":{"status":"unavailable"}},
        {"name":"missing","symbol":13}
      ]})");
    const auto all = atomic_candidates_query(report, Json::object());
    assert(all.at("functions").size() == 3);
    assert(all.at("coverage").at(0).at("releaseAcquireCandidates") == "truncated");
    assert(all.at("coverage").at(1).at("releaseAcquireCandidates") == "unavailable");
    assert(all.at("coverage").at(2).at("atomicOrders") == "absent");
    assert(all.at("readsFrom") == "unknown" && all.at("happensBefore") == "unknown");
    assert(all.at("provesDataRace") == false && all.at("provesRaceFreedom") == false);

    auto selected = atomic_candidates_query(report, Json{{"symbol",11},{"instruction",8},
        {"storageOrigin",Json{{"symbol",31}}}});
    assert(selected.at("functions").size() == 1);
    assert(selected.at("functions").at(0).at("releaseAcquireCandidates").size() == 1);
    assert(selected.at("functions").at(0).at("atomicOrders").empty());
    selected = atomic_candidates_query(report, Json{{"function","publish"},{"order","release"}});
    assert(selected.at("functions").at(0).at("atomicOrders").size() == 1);
    assert(atomic_candidates_query(report, Json{{"materialId","m2"}}).at("functions").empty());
    assert(atomic_candidates_query(Json::object(), Json::object()).at("status") == "unknown");
    bool rejected = false;
    try { atomic_candidates_query(report, Json{{"instruction",-1}}); }
    catch (const std::invalid_argument&) { rejected = true; }
    assert(rejected);

    // Results own their records and remain usable after the input is released.
    Json owned;
    {
        Json temporary = report;
        owned = atomic_candidates_query(temporary, Json{{"symbol",11}});
    }
    assert(owned.at("functions").at(0).at("releaseAcquireCandidates").size() == 2);
}
