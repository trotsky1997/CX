// SPDX-License-Identifier: Apache-2.0
#include "editor_advanced_test.hpp"
#include "../src/editor_type_occurrences.hpp"

using namespace cx::editor;
using namespace cx::editor::test;

int main() { return run([] {
    Client client;
    const auto uri = client.uri("occurrences.cpp");
    const string text = "int value;\nvalue = 1;\n";
    client.open(uri, text);
    const auto report = Json{
        {"format", "cxc.editor-facts.v1"}, {"columnUnit", "byte"}, {"unit", "unit-A"},
        {"types", Json::array({{{"id", 1}, {"spelling", "int"}}, {{"id", 2}, {"spelling", "long"}}})},
        {"observations", Json::array({
            {{"file", "occurrences.cpp"}, {"line", 1}, {"column", 1}, {"kind", "declaration"}, {"declared", 1}},
            {{"file", "occurrences.cpp"}, {"line", 2}, {"column", 1}, {"kind", "expression"}, {"computed", 1}, {"expected", 2}},
            {{"file", "occurrences.cpp"}, {"line", 2}, {"column", 9}, {"kind", "expression"}, {"computed", 2}}
        })}};
    client.import_facts(report);
    auto query = Json{{"snapshot", client.session.snapshot}, {"reportUnit", "unit-A"}, {"reportTypeId", 1}};
    auto result = native_type_occurrences(client.session, query);
    require(result["total"] == 2, "type id query should include matching declaration and expression");
    require(result["occurrences"][0]["role"] == "declared" && result["occurrences"][1]["role"] == "computed",
        "roles should identify source observations");
    query["roles"] = Json::array({"expected"});
    require(native_type_occurrences(client.session, query)["total"] == 0, "role filter should be applied");
    query["reportTypeId"] = 2;
    require(native_type_occurrences(client.session, query)["total"] == 2, "other report-local type id should remain distinct");
    query["reportUnit"] = "another-unit";
    require(native_type_occurrences(client.session, query)["total"] == 0, "unit identity should scope type ids");
    query["reportUnit"] = "unit-A";
    query["reportTypeId"] = 1;
    query["snapshot"] = client.session.snapshot - 1;
    require(client.error("cx/updateCxcFacts", {{"snapshot", query["snapshot"]}, {"documents", client.bindings()}, {"report", report}}).is_object(),
        "CXC import must reject an old snapshot");
    bool stale = false;
    try { (void)native_type_occurrences(client.session, query); }
    catch (const RpcFault& fault) { stale = fault.code == -32802; }
    require(stale, "occurrence query must reject a stale snapshot");
    client.change(uri, "int value;\nvalue = 2;\n", 2);
    query["snapshot"] = client.session.snapshot;
    require(native_type_occurrences(client.session, query)["total"] == 0, "edited document must invalidate imported occurrences");
}); }
