// SPDX-License-Identifier: Apache-2.0
#include "../src/editor_tsp_snapshot_query.hpp"

#include <cassert>

using namespace cx;
using namespace cx::editor;

int main() {
    const string uri = "file:///project/main.cx";
    const Json range = {{"start", {{"line", 0}, {"character", 0}}},
                        {"end", {{"line", 0}, {"character", 1}}}};
    Session session;
    session.snapshot = 7;
    session.documents[uri] = Json{{"text", "x"}, {"version", 3}, {"edited", true}};
    const Json params = {{"textDocument", {{"uri", uri}, {"version", 3}}},
                         {"snapshot", 7}, {"range", range}};
    session.facts = Json{{"format","cx-editor-facts/1"},{"snapshot",7},{"documents",Json::object()}};
    auto& facts = session.facts["documents"][uri];
    facts = Json{{"version",3},{"sourceText","x"},{"snapshot",7}};
    facts["nodes"] = Json::array({Json{{"range",range},{"computedType","Int"},{"expectedType","Number"}}});
    facts["declarations"] = Json::array({Json{{"range",range},{"name","x"},{"declaredType","Int"}}});
    Json result = native_snapshot_query(session, params);
    assert(result.at("status") == "ok");
    assert(result.at("declaredType") == "Int");
    assert(result.at("computedType") == "Int");
    assert(result.at("expectedType") == "Number");
    assert(result.at("declarations").size() == 1);
    session.facts["documents"][uri]["nodes"][0]["computedType"] = "Changed";
    assert(result.at("computedType") == "Int");

    Json stale_params = params;
    stale_params["snapshot"] = 6;
    assert(native_snapshot_query(session, stale_params).at("status") == "staleSnapshot");
    session.facts["snapshot"] = 6;
    assert(native_snapshot_query(session, params).at("status") == "staleSnapshot");
    session.facts["snapshot"] = 7;
    session.facts["documents"][uri]["sourceText"] = "old";
    assert(native_snapshot_query(session, params).at("status") == "staleSnapshot");
    session.facts["documents"][uri]["sourceText"] = "x";
    session.facts["documents"][uri]["nodes"] = Json::array();
    session.facts["documents"][uri]["declarations"] = Json::array();
    result = native_snapshot_query(session, params);
    assert(result.at("status") == "typeAbsent");
    assert(result.at("declaredType").is_null());
    assert(result.at("declarations").empty());

    Json invalid = params;
    invalid["range"]["end"]["character"] = -1;
    bool rejected = false;
    try { (void)native_snapshot_query(session, invalid); }
    catch (const RpcFault& fault) { rejected = fault.code == -32602; }
    assert(rejected);
}
