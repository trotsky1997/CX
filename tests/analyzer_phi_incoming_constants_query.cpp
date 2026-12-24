// SPDX-License-Identifier: Apache-2.0
#include <cx/analyzer/phi_incoming_constants_query.hpp>
#include <cassert>
#include <cstdint>
#include <limits>
#include <stdexcept>

namespace {
using Json = nlohmann::json;
using cx::analyzer::phi_incoming_constants_query;

Json program() {
    const Json first{{"predecessor", 1}, {"successor", 2}, {"destination", 3},
        {"status", 1}, {"sourceTemp", 4}, {"value", std::numeric_limits<std::int64_t>::min()}};
    const Json unknown{{"predecessor", 5}, {"successor", 2}, {"destination", 3},
        {"status", 0}, {"sourceTemp", nullptr}};
    const Json second{{"predecessor", 1}, {"successor", 2}, {"destination", 3},
        {"status", 2}, {"sourceTemp", 4}, {"value", std::numeric_limits<std::uint64_t>::max()}};
    return Json{{"factsSchema", "cxc.lowir-facts.v1"}, {"materialId", "m1"},
        {"functions", Json::array({
            Json{{"name", "alpha"}, {"symbol", 10}, {"phiIncomingConstants", Json::array({first, unknown, first})}},
            Json{{"name", "beta"}, {"symbol", 20}, {"phiIncomingConstants", Json::array({second})}},
            Json{{"name", "absent"}, {"symbol", 30}},
            Json{{"name", "empty"}, {"symbol", 40}, {"phiIncomingConstants", Json::array()}},
            Json{{"name", "unsupported"}, {"symbol", 50}, {"phiIncomingConstants", nullptr}}
        })}};
}

void identity_and_values() {
    const auto report = program();
    const auto all = phi_incoming_constants_query(report);
    assert(all.at("status") == "reported-subset");
    const auto& functions = all.at("functions");
    assert(functions.size() == 5);
    assert(functions.at(0).at("symbol") == 10);
    assert(functions.at(1).at("symbol") == 20);
    const auto& rows = functions.at(0).at("phiIncomingConstants");
    assert(rows.size() == 3);
    assert(rows.at(0) == rows.at(2));
    assert(rows.at(0).at("value").get<std::int64_t>() == std::numeric_limits<std::int64_t>::min());
    assert(rows.at(1).at("sourceTemp").is_null());
    assert(!rows.at(1).contains("value"));
    const auto& value = functions.at(1).at("phiIncomingConstants").at(0).at("value");
    assert(value.is_number_unsigned());
    assert(value.get<std::uint64_t>() == std::numeric_limits<std::uint64_t>::max());
    assert(functions.at(2).at("coverage").at("status") == "absent");
    assert(functions.at(3).at("coverage").at("status") == "reported");
    assert(functions.at(3).at("phiIncomingConstants").empty());
    assert(functions.at(4).at("coverage").at("status") == "unsupported");
}

void selectors_and_limits() {
    const auto report = program();
    const auto selected = phi_incoming_constants_query(report,
        Json{{"function", "alpha"}, {"symbol", 10}, {"predecessor", 5},
             {"successor", 2}, {"destination", 3}, {"sourceTemp", nullptr}});
    assert(selected.at("functions").size() == 1);
    const auto& rows = selected.at("functions").at(0).at("phiIncomingConstants");
    assert(rows.size() == 1 && rows.at(0).at("status") == 0);
    const auto temp = phi_incoming_constants_query(report, Json{{"symbol", 20}, {"sourceTemp", 4}});
    assert(temp.at("functions").at(0).at("function") == "beta");
    assert(temp.at("functions").at(0).at("phiIncomingConstants").size() == 1);
    const auto limited = phi_incoming_constants_query(report, Json{{"function", "alpha"}, {"maxRecords", 2}}, 10);
    assert(limited.at("maxRecords") == 2 && limited.at("truncated") == true);
    assert(limited.at("functions").at(0).at("truncated") == true);
    assert(limited.at("functions").at(0).at("phiIncomingConstants").size() == 2);
    const auto zero = phi_incoming_constants_query(report, Json::object(), 0);
    assert(zero.at("truncated") == true && zero.at("functions").empty());
    const auto exact = phi_incoming_constants_query(report, Json{{"function", "beta"}}, 1);
    assert(exact.at("truncated") == false);
    const auto stale = phi_incoming_constants_query(report, Json{{"materialId", "old"}});
    assert(stale.at("status") == "unknown" && stale.at("functions").empty());
    const auto missing = phi_incoming_constants_query(report, Json{{"function", "alpha"}, {"symbol", 20}});
    assert(missing.at("status") == "unknown" && missing.at("functions").empty());
}

void invalid_inputs() {
    assert(phi_incoming_constants_query(Json::object()).at("status") == "unknown");
    const Json no_functions{{"factsSchema", "cxc.lowir-facts.v1"}};
    assert(phi_incoming_constants_query(no_functions).at("status") == "unknown");
    bool rejected = false;
    try { phi_incoming_constants_query(program(), Json{{"successor", -1}}); }
    catch (const std::invalid_argument&) { rejected = true; }
    assert(rejected);
    rejected = false;
    try { phi_incoming_constants_query(program(), Json{{"sourceTemp", 1.5}}); }
    catch (const std::invalid_argument&) { rejected = true; }
    assert(rejected);
}
}

int main() {
    identity_and_values();
    selectors_and_limits();
    invalid_inputs();
}
