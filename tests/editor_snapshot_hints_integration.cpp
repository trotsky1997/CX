// SPDX-License-Identifier: Apache-2.0
#include "editor_advanced_test.hpp"
using namespace cx;
using namespace cx::editor;
using namespace cx::editor::test;
int main() { return run([] {
    Client client;
    const auto uri = client.uri("explicit-hints.cpp");
    const string source = "auto value = 42;\nconsume(value, 7);\n";
    const auto name = source.find("value"), argument = source.find("value", name + 1), count = source.find("7");
    client.open(uri, source, 2);
    const Json bounds{{"textDocument", {{"uri", uri}}}, {"range", range(source, 0, source.size())}};
    require(client.request("textDocument/inlayHint", bounds).empty(), "written auto and argument syntax alone establish no compiler hints");
    auto facts = typed(uri, 2, Json::array(), Json::array({
        {{"range", range(source, name, name+5)}, {"computed", native("int")}},
        {{"range", range(source, count, count)}, {"computed", native("int")}}
    }));
    auto& document = facts["documents"][uri];
    document["sourceText"] = source;
    document["autoTypes"] = Json::array({{{"range", range(source, 0, 4)}, {"type", "int"}}});
    document["calls"] = Json::array({{{"parameters", Json::array({{{"name", "item"}}, {{"name", "count"}}})},
        {"arguments", Json::array({{{"range", range(source, argument, argument+5)}, {"parameterIndex", 0}},
                                   {{"range", range(source, count, count+1)}, {"parameterName", "count"}}})}}});
    document["declarations"] = Json::array({{{"name", "value"}, {"range", range(source, name, name+5)}, {"declaredType", native("int")}}});
    client.import_facts(facts);
    const auto hints = client.request("textDocument/inlayHint", bounds);
    bool auto_type = false, computed = false, item_name = false, count_name = false;
    for (const auto& hint : hints) {
        if (hint["position"] == offset_position(source, 4) && hint["label"] == ": int") auto_type = true;
        if (hint["position"] == offset_position(source, name+5) && hint["label"] == ": int") computed = true;
        if (hint["position"] == offset_position(source, argument) && hint["label"] == "item:") item_name = true;
        if (hint["position"] == offset_position(source, count) && hint["label"] == "count:") count_name = true;
    }
    require(auto_type && computed && item_name && count_name, "ordinary fact import feeds auto, native computed and parameter-name hints");
    require(client.request("textDocument/prepareCallHierarchy", at(uri, source, argument)).empty(), "parameter hint evidence never invents resolved caller/callee identities");
    Json query{{"textDocument", {{"uri", uri}, {"version", 2}}}, {"snapshot", client.session.snapshot}, {"range", range(source, name, name+5)}};
    const auto result = client.request("cx/typeSnapshot", query);
    require(result["status"] == "ok" && result["computedType"]["spelling"] == "int" && result["declaredType"]["spelling"] == "int", "snapshot extension reads actual normalized native types and declarations");
    require(result["expectedType"].is_null() && result["declarations"].size() == 1, "missing expected type remains null and declarations retain their exact range");
    auto point_query = query; point_query["range"] = range(source, count, count);
    require(client.request("cx/typeSnapshot", point_query)["computedType"]["spelling"] == "int", "point-only compiler observation is queryable only at its real point range");
    point_query["range"] = range(source, count, count+1);
    require(client.request("cx/typeSnapshot", point_query)["status"] == "typeAbsent", "point evidence does not become an invented expression extent");
    auto invalid = query; invalid["range"]["end"] = {{"line", 999}, {"character", 0}};
    require(client.error("cx/typeSnapshot", invalid)["code"] == -32602, "out-of-buffer query range has an explicit parameter error");
    client.change(uri, source, 3);
    require(client.request("cx/typeSnapshot", query)["status"] == "staleSnapshot", "old requested snapshot returns its actual stale state");
    require(client.request("textDocument/inlayHint", bounds).empty(), "hints from the old compiler snapshot are unavailable after an edit");
}); }
