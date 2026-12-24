// SPDX-License-Identifier: Apache-2.0
#include "editor_advanced_test.hpp"

using namespace cx;
using namespace cx::editor;
using namespace cx::editor::test;

namespace {
Json candidate(const string& uri, const char* id, const char* name, const char* detail,
               const char* documentation, Json origin = nullptr) {
    return {{"identity", {{"provider", "explicit-provider"}, {"id", id}}},
        {"name", name}, {"kind", 12}, {"textDocument", {{"uri", uri}, {"version", 7}}},
        {"completion", {{"label", name}, {"detail", detail}, {"documentation", documentation},
            {"insertText", name}, {"sortText", "001"}, {"filterText", name},
            {"origin", origin}}}};
}

void publish(Client& client, const string& uri, const string& source, Json workspace,
             Json symbols = Json::array(), Json completions = Json::array()) {
    const Json facts{{"format", "cx-editor-facts/1"}, {"provider", "explicit-provider"},
        {"snapshot", client.session.snapshot}, {"language", "cpp"},
        {"workspaceCompletions", workspace}, {"documents", {{uri, {
            {"version", client.session.documents.at(uri).at("version")}, {"sourceText", source},
            {"language", "cpp"}, {"symbols", symbols}, {"completions", completions}}}}}};
    client.request("cx/updateFacts", {{"snapshot", client.session.snapshot}, {"facts", facts}});
}

Json complete(Client& client, const string& uri, const string& source, std::size_t offset) {
    return client.request("textDocument/completion", at(uri, source, offset));
}

Json by_id(const Json& result, const char* id) {
    for (const auto& item : result.at("items")) {
        if (item.contains("data") && item.at("data").is_object() &&
            item.at("data").contains("identity") &&
            item.at("data").at("identity").at("id") == id) return item;
    }
    return nullptr;
}

void resolve_properties(Client& client, Json properties) {
    client.session.client_capabilities["textDocument"]["completion"]["completionItem"]
        ["resolveSupport"]["properties"] = std::move(properties);
}
}

int main() { return run([] {
    Client client;
    const auto uri = client.uri("completion-resolve.cpp");
    const string source = "#include <base.hpp>\r\nint main() { const char* marker = \"😀\"; su; }\r\n";
    client.open(uri, source, 7);
    const auto cursor = source.find("su;") + 2;
    auto first = candidate(uri, "sum:int", "summation", "int summation(int count)",
        "Adds the supplied count.", {{"kind", "header"}, {"name", "cx/math.hpp"}, {"style", "angle"}});
    auto second = candidate(uri, "sum:double", "summation", "double summation(double value)",
        "Adds a floating-point value.");
    publish(client, uri, source, Json::array({first, second}));

    const auto capabilities = cxlsp_capabilities(client.session);
    require(capabilities.at("completionProvider").at("resolveProvider") == true,
        "completion resolution is advertised");
    resolve_properties(client, Json::array({"detail", "documentation"}));
    const auto list = complete(client, uri, source, cursor);
    const auto one = by_id(list, "sum:int");
    const auto two = by_id(list, "sum:double");
    require(!one.is_null() && !two.is_null(), "workspace overloads retain distinct identities");
    require(!one.contains("detail") && !one.contains("documentation"), "negotiated fields are deferred");
    require(one.at("textEdit").at("newText") == "summation" &&
        one.at("textEdit").at("range") == range(source, cursor - 2, cursor), "insertion is final before resolution");
    require(one.at("additionalTextEdits").at(0).at("newText") == "#include <cx/math.hpp>\r\n" &&
        one.at("additionalTextEdits").at(0).at("range").at("start") == Json{{"line", 1}, {"character", 0}},
        "import edit is available before resolution");
    require(one.at("sortText") == "001" && one.at("filterText") == "summation", "ranking and filtering are available immediately");
    require(one.at("data").at("version") == 7 && one.at("data").at("snapshot") == client.session.snapshot,
        "completion is bound to the current document and snapshot");
    const auto resolved = client.request("completionItem/resolve", one);
    require(resolved.at("detail") == "int summation(int count)" &&
        resolved.at("documentation") == "Adds the supplied count.", "first overload resolves its supplied fields");
    auto expected = one;
    expected["detail"] = resolved.at("detail");
    expected["documentation"] = resolved.at("documentation");
    require(resolved == expected, "resolution preserves all insertion and ranking fields");
    const auto resolved_two = client.request("completionItem/resolve", two);
    require(resolved_two.at("detail") == "double summation(double value)" &&
        resolved_two.at("documentation") == "Adds a floating-point value.", "overload resolution uses identity");

    const Json ordinary{{"label", "sum"}, {"insertText", "sum"}, {"data", {{"foreign", true}}}};
    require(client.request("completionItem/resolve", ordinary) == ordinary, "foreign completion data is preserved");
    const Json plain{{"label", "sum"}};
    require(client.request("completionItem/resolve", plain) == plain, "ordinary items pass through unchanged");

    resolve_properties(client, Json::array({"detail"}));
    const auto detail_only = by_id(complete(client, uri, source, cursor), "sum:int");
    require(!detail_only.contains("detail") && detail_only.contains("documentation"), "only advertised detail is deferred");
    const auto detail_resolved = client.request("completionItem/resolve", detail_only);
    require(detail_resolved.at("detail") == "int summation(int count)" &&
        detail_resolved.at("documentation") == detail_only.at("documentation"), "unadvertised documentation stays eager");
    resolve_properties(client, Json::array({"documentation"}));
    const auto doc_only = by_id(complete(client, uri, source, cursor), "sum:int");
    require(doc_only.contains("detail") && !doc_only.contains("documentation"), "only advertised documentation is deferred");
    const auto doc_resolved = client.request("completionItem/resolve", doc_only);
    require(doc_resolved.at("detail") == doc_only.at("detail") &&
        doc_resolved.at("documentation") == "Adds the supplied count.", "documentation resolves independently");
    client.session.client_capabilities["textDocument"]["completion"]["completionItem"].erase("resolveSupport");
    const auto eager = by_id(complete(client, uri, source, cursor), "sum:int");
    require(eager.at("detail") == "int summation(int count)" &&
        eager.at("documentation") == "Adds the supplied count.", "clients without resolve support receive eager fields");

    resolve_properties(client, Json::array({"detail", "documentation"}));
    const string edited = source + "// changed\r\n";
    client.change(uri, edited, 8);
    require(client.error("completionItem/resolve", one).at("code") == -32801, "edited buffers reject stale completion items");
    publish(client, uri, edited, Json::array({first, second}));
    require(client.error("completionItem/resolve", one).at("code") == -32801, "new facts cannot revive stale items");

    // A nested declaration supplies its own completion identity and fields.
    const auto nested_uri = client.uri("completion-nested.cpp");
    const string nested_source = "namespace outer { namespace inner { int summation(int n); } }\nint main() { su; }\n";
    client.open(nested_uri, nested_source, 7);
    const auto start = nested_source.find("int summation");
    const Json leaf{{"name", "summation"}, {"symbolId", "nested:sum"}, {"kind", 12},
        {"range", range(nested_source, start, start + 21)},
        {"completion", {{"label", "summation"}, {"detail", "int summation(int n)"}}}};
    const auto line_end = nested_source.find('\n');
    const Json inner{{"name", "inner"}, {"kind", 3},
        {"range", range(nested_source, nested_source.find("namespace inner"), line_end - 2)},
        {"children", Json::array({leaf})}};
    const Json outer{{"name", "outer"}, {"kind", 3},
        {"range", range(nested_source, 0, line_end)}, {"children", Json::array({inner})}};
    publish(client, nested_uri, nested_source, Json::array(), Json::array({outer}));
    const auto nested = by_id(complete(client, nested_uri, nested_source, nested_source.find("su;") + 2), "nested:sum");
    require(!nested.is_null(), "nested document symbol is available for completion");
    const auto nested_resolved = client.request("completionItem/resolve", nested);
    require(nested_resolved.at("detail") == "int summation(int n)", "nested symbol resolves its own detail");
}); }
