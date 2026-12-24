// SPDX-License-Identifier: Apache-2.0
#include <cx/analyzer/lock_order_query.hpp>
#include <cassert>
#include <string>

using cx::analyzer::lock_order_query;
using Json = nlohmann::json;

static Json edge(unsigned caller, unsigned callee, unsigned instruction, unsigned kind = 0) {
    return {{"caller", caller}, {"callee", callee}, {"instruction", instruction}, {"targetKind", kind}};
}
static Json origin(unsigned caller, unsigned callee, unsigned instruction, unsigned id) {
    return {{"caller", caller}, {"callee", callee}, {"instruction", instruction}, {"ordinal", 0},
            {"unknown", false}, {"origins", Json::array({Json{{"kind", 1}, {"id", id}}})},
            {"line", instruction + 10}, {"column", 2}};
}
static Json function(unsigned symbol, Json blocks = Json::array({0})) {
    return {{"name", "f" + std::to_string(symbol)}, {"symbol", symbol}, {"feasibleCfg", {{"blockIds", blocks}}}};
}
static Json query() {
    return {{"acquireSymbols", Json::array({100, 101})}, {"releaseSymbols", Json::array({102})}};
}
static Json report(Json edges, Json origins, Json functions) {
    return {{"factsSchema", "cxc.lowir-facts.v1"}, {"materialId", "own-locks"},
            {"callGraph", {{"edges", edges}}},
            {"callArgumentOrigins", {{"status", "computed"}, {"completed", true}, {"arguments", origins}}},
            {"functions", functions}};
}
static void check_balance(const Json& row, const char* classification, unsigned symbol,
                          unsigned instruction, Json prior) {
    assert(row.at("classification") == classification);
    assert(row.at("caller") == 1);
    assert(row.at("function") == "f1");
    assert(row.at("symbol") == symbol);
    assert(row.at("instruction") == instruction);
    assert(row.at("line") == instruction + 10);
    assert(row.at("priorInstruction") == prior);
    if (prior.is_null()) assert(row.at("priorLine").is_null());
    else assert(row.at("priorLine") == prior.get<unsigned>() + 10);
}
int main() {
    auto base = report(Json::array({edge(1,100,1),edge(1,101,2,2),edge(2,101,3,2),edge(2,100,4)}),
        Json::array({origin(1,100,1,10),origin(1,101,2,20),origin(2,101,3,20),origin(2,100,4,10)}),
        Json::array({function(1),function(2)}));
    auto result = lock_order_query(base, query());
    assert(result.at("orders").size() == 2);
    assert(result.at("orders").at(0).at("fromSymbol") == 10);
    assert(result.at("orders").at(0).at("toSymbol") == 20);
    assert(result.at("orders").at(1).at("fromSymbol") == 20);
    assert(result.at("orders").at(1).at("toSymbol") == 10);
    assert(result.at("cycles").size() == 1);
    assert(result.at("cycles")[0].at("locks") == Json::array({10, 20, 10}));
    assert(result.at("provesDeadlock") == false);
    assert(result.at("provesRace") == false);
    assert(result.at("balanceCandidates").empty());

    auto unknown = base;
    unknown["callArgumentOrigins"]["arguments"][0]["unknown"] = true;
    result = lock_order_query(unknown, query());
    assert(result.at("orders").size() == 1);
    assert(result.at("cycles").empty());
    assert(result.at("status") == "partial");
    auto multi = base;
    multi["functions"][0]["feasibleCfg"]["blockIds"] = Json::array({0,1});
    assert(lock_order_query(multi, query()).at("orders").size() == 1);
    auto released = report(Json::array({edge(1,100,1),edge(1,102,2),edge(1,101,3)}),
        Json::array({origin(1,100,1,10),origin(1,102,2,10),origin(1,101,3,20)}),
        Json::array({function(1)}));
    result = lock_order_query(released, query());
    assert(result.at("orders").empty());
    assert(result.at("balanceCandidates").empty());
    auto indirect = released;
    indirect["callGraph"]["edges"][1]["targetKind"] = 3;
    assert(lock_order_query(indirect, query()).at("status") == "partial");
    auto stale = base;
    stale["factsSchema"] = "old";
    result = lock_order_query(stale, query());
    assert(result.at("status") == "unknown");
    assert(result.at("balanceCandidates").empty());
    auto incomplete = base;
    incomplete["callArgumentOrigins"]["completed"] = false;
    assert(lock_order_query(incomplete, query()).at("status") == "partial");
    auto three = report(Json::array({edge(1,100,1),edge(1,100,2),edge(2,100,3),edge(2,100,4),edge(3,100,5),edge(3,100,6)}),
        Json::array({origin(1,100,1,10),origin(1,100,2,20),origin(2,100,3,20),origin(2,100,4,30),origin(3,100,5,30),origin(3,100,6,10)}),
        Json::array({function(1),function(2),function(3)}));
    result = lock_order_query(three, query());
    assert(result.at("orders").size() == 3);
    assert(result.at("cycles")[0].at("locks") == Json::array({10, 20, 30, 10}));

    // Repeated acquisition retains the most recent observed acquisition.
    auto repeated = report(Json::array({edge(1,100,1),edge(1,101,2),edge(1,100,3),
                                         edge(1,102,4),edge(1,100,5)}),
        Json::array({origin(1,100,1,10),origin(1,101,2,10),origin(1,100,3,10),
                     origin(1,102,4,10),origin(1,100,5,10)}), Json::array({function(1)}));
    result = lock_order_query(repeated, query());
    const auto& repeats = result.at("balanceCandidates");
    assert(repeats.size() == 3);
    check_balance(repeats[0], "candidate-repeat-acquisition", 10, 2, 1);
    check_balance(repeats[1], "candidate-repeat-acquisition", 10, 3, 2);
    check_balance(repeats[2], "candidate-repeat-acquisition", 10, 5, 2);
    assert(result.at("orders").empty());

    auto unmatched = report(Json::array({edge(1,102,1),edge(1,100,2),edge(1,102,3),edge(1,102,4)}),
        Json::array({origin(1,102,1,10),origin(1,100,2,10),origin(1,102,3,10),origin(1,102,4,10)}),
        Json::array({function(1)}));
    result = lock_order_query(unmatched, query());
    assert(result.at("balanceCandidates").size() == 2);
    check_balance(result.at("balanceCandidates")[0], "candidate-release-without-observed-acquisition", 10, 1, nullptr);
    check_balance(result.at("balanceCandidates")[1], "candidate-release-without-observed-acquisition", 10, 4, nullptr);

    auto paired = report(Json::array({edge(1,100,1),edge(1,101,2),edge(1,102,3),edge(1,102,4)}),
        Json::array({origin(1,100,1,10),origin(1,101,2,20),origin(1,102,3,20),origin(1,102,4,10)}),
        Json::array({function(1)}));
    result = lock_order_query(paired, query());
    assert(result.at("balanceCandidates").empty());
    assert(result.at("orders").size() == 1);

    // Unknown argument origins invalidate the observed state and suppress
    // unmatched-release evidence after the boundary.
    auto boundary = report(Json::array({edge(1,100,1),edge(1,100,2),edge(1,102,3),
                                         edge(1,100,4),edge(1,100,5)}),
        Json::array({origin(1,100,1,10),origin(1,100,2,20),origin(1,102,3,10),
                     origin(1,100,4,10),origin(1,100,5,10)}), Json::array({function(1)}));
    boundary["callArgumentOrigins"]["arguments"][1]["unknown"] = true;
    result = lock_order_query(boundary, query());
    assert(result.at("status") == "partial");
    assert(result.at("balanceCandidates").size() == 1);
    check_balance(result.at("balanceCandidates")[0], "candidate-repeat-acquisition", 10, 5, 4);
    auto opaque = boundary;
    opaque["callArgumentOrigins"]["arguments"][1]["unknown"] = false;
    opaque["callGraph"]["edges"][1]["callee"] = 999;
    result = lock_order_query(opaque, query());
    assert(result.at("balanceCandidates").size() == 1);
    check_balance(result.at("balanceCandidates")[0], "candidate-repeat-acquisition", 10, 5, 4);
    opaque["callGraph"]["edges"][1]["callee"] = 100;
    opaque["callGraph"]["edges"][1]["targetKind"] = 3;
    result = lock_order_query(opaque, query());
    assert(result.at("balanceCandidates").size() == 1);
    check_balance(result.at("balanceCandidates")[0], "candidate-repeat-acquisition", 10, 5, 4);

    // A multi-block function without CFG edges cannot supply a path.
    auto unavailable = repeated;
    unavailable["functions"][0]["feasibleCfg"]["blockIds"] = Json::array({0,1});
    result = lock_order_query(unavailable, query());
    assert(result.at("balanceCandidates").empty());
    assert(result.at("status") == "unknown");

    // Separate functions never share held locks or prior instructions.
    auto separate = report(Json::array({edge(1,100,1),edge(2,100,2),edge(2,102,3)}),
        Json::array({origin(1,100,1,10),origin(2,100,2,10),origin(2,102,3,10)}),
        Json::array({function(1),function(2)}));
    assert(lock_order_query(separate, query()).at("balanceCandidates").empty());
}
