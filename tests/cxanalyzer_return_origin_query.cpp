// SPDX-License-Identifier: Apache-2.0
#include <cx/analyzer/return_origin_query.hpp>
#include <cassert>
#include <stdexcept>
#include <utility>

using nlohmann::json;
using namespace cx::analyzer;

int main() {
    // Program-local IDs deliberately overlap with IDs in other functions.
    const json report = json::parse(R"json({
      "factsSchema":"cxc.lowir-facts.v1", "materialId":"m1", "reportId":"r1",
      "functions":[
        {"name":"f", "symbol":10,
         "callArgumentOrigins":{"status":"computed","completed":true,"rows":[
           {"instruction":7,"callee":20,"ordinal":0,"origin":{"kind":"local","slot":2}},
           {"instruction":7,"callee":20,"ordinal":1,"origin":{"kind":"parameter","parameter":0}},
           {"instruction":8,"callee":30,"ordinal":0,"origin":{"kind":"unknown"}}]},
         "returnPointerOrigins":{"status":"computed","rows":[
           {"instruction":9,"origin":{"kind":"global","symbol":40}},
           {"instruction":10,"origin":{"kind":"unknown"}}]}},
        {"name":"g", "symbol":11,
         "callArgumentOrigins":{"status":"computed","rows":[
           {"instruction":7,"callee":20,"ordinal":0,"origin":{"kind":"parameter","parameter":1}}]},
         "returnPointerOrigins":{"status":"unavailable","rows":[{"origin":{"kind":"local","slot":3}}]}}
      ]})json");

    json owned = report;
    ReturnOriginQuery query(owned);
    owned["functions"] = json::array();
    auto all = query.query();
    assert(all.at("status") == "reported-subset");
    assert(all.at("functions").size() == 2);
    const auto& f = all.at("functions").at(0);
    assert(f.at("callArgumentOrigins").size() == 3);
    assert(f.at("returnPointerOrigins").at(0).at("origin").at("kind") == "global");
    assert(f.at("returnPointerOrigins").at(1).at("origin").at("kind") == "unknown");
    assert(all.at("functions").at(1).at("returnPointerOrigins").empty());
    assert(all.at("coverage").at(1).at("returnPointerOrigins") == "unavailable");

    auto selected = query.query({{"materialId","m1"},{"reportId","r1"},{"caller",10},
        {"callee",20},{"instruction",7},{"ordinal",1}});
    assert(selected.at("functions").size() == 1);
    const auto& rows = selected.at("functions").at(0).at("callArgumentOrigins");
    assert(rows.size() == 1 && rows.at(0).at("origin").at("kind") == "parameter");
    assert(selected.at("functions").at(0).at("returnPointerOrigins").empty());
    auto local = query.query({{"function","f"},{"symbol",10},{"instruction",7},{"ordinal",0}});
    assert(local.at("functions").at(0).at("callArgumentOrigins").at(0).at("origin").at("kind") == "local");
    auto wrong = query.query({{"materialId","other"},{"symbol",10}});
    assert(wrong.at("status") == "unknown" && wrong.at("functions").empty());
    auto bounded = query.query(json::object(), {1, 2});
    assert(bounded.at("status") == "partial" && bounded.at("truncated") == true);
    assert(bounded.at("functions").at(0).at("callArgumentOrigins").size() == 2);
    assert(return_origin_query(json::object()).at("status") == "unknown");
    bool rejected = false;
    try { query.query({{"ordinal",-1}}); } catch (const std::invalid_argument&) { rejected = true; }
    assert(rejected);
    return 0;
}
