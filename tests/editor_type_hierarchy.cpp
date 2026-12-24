// SPDX-License-Identifier: Apache-2.0
#include "../src/editor_type_hierarchy.hpp"

#include <cassert>

using namespace cx::editor;

namespace {
Json range(int first, int last) {
    return {{"start", {{"line", 0}, {"character", first}}},
            {"end", {{"line", 0}, {"character", last}}}};
}

Json type(const char* id, const char* name, int first, int last, Json bases = Json::array()) {
    return {{"identity", id}, {"name", name}, {"kind", 5}, {"range", range(first, last)}, {"supertypes", bases}};
}

void open_doc(Session& s, const string& uri, const Json& types) {
    const string text = "Base Child Other";
    s.documents[uri] = {{"uri", uri}, {"version", 1}, {"text", text}};
    s.provider_facts["documents"][uri] = {{"version", 1}, {"sourceText", text}, {"types", types}};
}
}

int main() {
    Session s;
    s.snapshot = 7;
    s.provider_facts = {{"snapshot", 7}, {"documents", Json::object()}};
    const string uri = "file:///workspace/types.cx";
    open_doc(s, uri, Json::array({type("base", "Base", 0, 4),
                                  type("child", "Child", 5, 10, Json::array({"base"})),
                                  type("other", "Other", 11, 16)}));

    const Json params{{"textDocument", {{"uri", uri}, {"version", 1}}},
                      {"position", {{"line", 0}, {"character", 6}}}};
    const Json prepared = lsp_type_hierarchy(s, "textDocument/prepareTypeHierarchy", params);
    assert(prepared.is_array() && prepared.size() == 1);
    assert(prepared[0]["name"] == "Child");
    assert(prepared[0]["data"]["snapshot"] == 7);
    assert(prepared[0]["data"]["identity"] == "identity:\"child\"");

    const Json request{{"item", prepared[0]}};
    const Json supers = lsp_type_hierarchy(s, "typeHierarchy/supertypes", request);
    assert(supers.is_array() && supers.size() == 1 && supers[0]["name"] == "Base");
    const Json subs = lsp_type_hierarchy(s, "typeHierarchy/subtypes", Json{{"item", supers[0]}});
    assert(subs.is_array() && subs.size() == 1 && subs[0]["name"] == "Child");

    s.snapshot = 8;
    bool stale = false;
    try { (void)lsp_type_hierarchy(s, "typeHierarchy/supertypes", request); }
    catch (const RpcFault& fault) { stale = fault.code == -32802; }
    assert(stale);

    Session duplicate;
    duplicate.snapshot = 2;
    duplicate.provider_facts = {{"snapshot", 2}, {"documents", Json::object()}};
    open_doc(duplicate, uri, Json::array({type("same", "One", 0, 4), type("same", "One", 0, 4)}));
    duplicate.provider_facts["snapshot"] = 2;
    const Json dup_params{{"textDocument", {{"uri", uri}, {"version", 1}}},
                          {"position", {{"line", 0}, {"character", 1}}}};
    const Json dup = lsp_type_hierarchy(duplicate, "textDocument/prepareTypeHierarchy", dup_params);
    assert(dup.is_array() && dup.size() == 1);

    // Stale and closed source documents cannot contribute provider facts.
    duplicate.documents[uri]["version"] = 2;
    assert(lsp_type_hierarchy(duplicate, "textDocument/prepareTypeHierarchy", dup_params).is_array());
    assert(lsp_type_hierarchy(duplicate, "textDocument/prepareTypeHierarchy", dup_params).empty());

    // Equal names without an explicit inheritance identity do not form edges.
    Session same_name;
    same_name.snapshot = 1;
    same_name.provider_facts = {{"snapshot", 1}, {"documents", Json::object()}};
    open_doc(same_name, uri, Json::array({type("a", "Node", 0, 4), type("b", "Node", 5, 10)}));
    same_name.provider_facts["snapshot"] = 1;
    const Json a = lsp_type_hierarchy(same_name, "textDocument/prepareTypeHierarchy",
        Json{{"textDocument", {{"uri", uri}, {"version", 1}}}, {"position", {{"line", 0}, {"character", 1}}}})[0];
    assert(lsp_type_hierarchy(same_name, "typeHierarchy/subtypes", Json{{"item", a}}).empty());
    return 0;
}
