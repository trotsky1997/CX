// SPDX-License-Identifier: Apache-2.0
#include "editor_advanced_test.hpp"
using namespace cx;
using namespace cx::editor;
using namespace cx::editor::test;
int main() { return run([] {
    Client client;
    const auto uri = client.uri("conversion.cpp"), other = client.uri("other.cpp");
    const string text = "void publish(int);\nvoid f() { publish(\"bad\"); }\n";
    client.open(uri, text, 7);
    client.open(other, "int other = 1;", 2);
    const auto previous = client.session.snapshot;
    const auto imported = client.import_facts(Json::array({conversion(u8(client.session.root/"conversion.cpp"), 2, 20, 24)}));
    require(imported["accepted"] == true && imported["snapshot"] == previous+1, "real import advances current snapshot");
    require(client.session.documents.size() == 2, "import must not replace the live open-document set");
    const auto begin = text.find("\"bad\"");
    const auto where = range(text, begin, begin+5);
    const Json query = {{"snapshot", client.session.snapshot}, {"arg", {{"uri", uri}, {"range", where}}}};
    require(client.request("typeServer/getComputedType", query)["spelling"] == "const char*", "TSP computed consumes explicit actual conversion type");
    require(client.request("typeServer/getExpectedType", query)["spelling"] == "int", "TSP expected consumes explicit expected conversion type");
    require(client.request("typeServer/getDeclaredType", query).is_null(), "missing declaration remains unavailable");
    const auto availability = client.request("cx/typeAvailability", {{"textDocument", {{"uri", uri}}}});
    require(availability["computed"] == true && availability["declared"] == false, "availability distinguishes populated fields");
    const auto hover = client.request("textDocument/hover", at(uri, text, begin+1));
    require(hover["contents"]["value"].get<string>().find("Expected: int") != string::npos, "ordinary editor hover displays actual conversion facts");
    auto bindings = client.bindings();
    bindings[uri]["text"] = "different text";
    const auto stale = client.error("cx/updateCxcFacts", {{"snapshot", client.session.snapshot}, {"documents", bindings}, {"report", Json::array()}});
    require(stale["code"] == -32802, "same-version but different source text cannot replace current facts");
    client.change(uri, text + "\n", 8);
    const auto after = client.request("cx/typeAvailability", {{"textDocument", {{"uri", uri}}}});
    require(after["computed"] == false, "edited document loses old type facts");
    const auto hints = client.request("textDocument/inlayHint", {{"textDocument", {{"uri", uri}}}, {"range", range(text+"\n", 0, text.size()+1)}});
    require(hints.empty(), "stale inference cannot become an inlay hint");
    Client semantic;
    const auto typed_uri = semantic.uri("semantic.cpp");
    const string typed_text = "const char* marker = \"😀\"; int known = 1;\n";
    const auto known = typed_text.find("known");
    semantic.open(typed_uri, typed_text, 5);
    const Json report = {{"format", "cxc.editor-facts.v1"}, {"unit", u8(semantic.session.root/"semantic.cpp")}, {"columnUnit", "byte"},
        {"types", Json::array({{{"id", 3}, {"spelling", "int"}, {"kind", "integer"}}})},
        {"observations", Json::array({{{"file", u8(semantic.session.root/"semantic.cpp")}, {"line", 1}, {"column", known+1},
            {"kind", "declaration"}, {"name", "known"}, {"entity", 8}, {"computed", 3}, {"declared", 3}, {"expected", nullptr}}})}};
    semantic.import_facts(report);
    const auto point_range = range(typed_text, known, known);
    const Json typed_query = {{"snapshot", semantic.session.snapshot}, {"arg", {{"uri", typed_uri}, {"range", point_range}}}};
    require(semantic.request("typeServer/getDeclaredType", typed_query)["spelling"] == "int", "declared query is backed by the actual semantic report table");
    require(semantic.request("typeServer/getExpectedType", typed_query).is_null(), "unknown semantic expected type stays unavailable");
    require(!semantic.request("textDocument/hover", at(typed_uri, typed_text, known)).is_null(), "semantic point participates in normal hover");
    require(semantic.request("textDocument/prepareRename", at(typed_uri, typed_text, known)).is_null(), "semantic point cannot manufacture exact rename evidence");
    require(semantic.request("textDocument/inlayHint", {{"textDocument", {{"uri", typed_uri}}}, {"range", range(typed_text, 0, typed_text.size())}}).empty(),
        "point-only observations cannot create an inferred identifier-end hint");
}); }

