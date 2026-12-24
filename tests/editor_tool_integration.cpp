// SPDX-License-Identifier: Apache-2.0
#include "editor_advanced_test.hpp"
using namespace cx;
using namespace cx::editor;
using namespace cx::editor::test;
namespace {
Json symbol(const string& text, const char* name, const char* id, std::size_t begin, std::size_t end, std::size_t selection) {
    return {{"name", name}, {"kind", 12}, {"symbolId", id}, {"range", range(text, begin, end)},
        {"selectionRange", range(text, selection, selection + 1)}};
}
bool contains_rule(const Json& items, const char* rule) {
    for (const auto& item : items) if (item.value("code", string{}) == rule && item.value("source", string{}) == "CXLINT") return true;
    return false;
}
Json apply_delta(Json data, const Json& response) {
    if (response.contains("data")) return response.at("data");
    for (auto it = response.at("edits").rbegin(); it != response.at("edits").rend(); ++it) {
        const auto start = it->at("start").get<std::size_t>();
        const auto count = it->at("deleteCount").get<std::size_t>();
        data.erase(data.begin() + static_cast<std::ptrdiff_t>(start), data.begin() + static_cast<std::ptrdiff_t>(start + count));
        if (it->contains("data")) data.insert(data.begin() + static_cast<std::ptrdiff_t>(start), it->at("data").begin(), it->at("data").end());
    }
    return data;
}
}
int main() { return run([] {
    Client client;
    auto caps = cxlsp_capabilities(client.session);
    require(caps.at("callHierarchyProvider") == true && caps.at("typeHierarchyProvider") == true, "hierarchy methods are advertised by the actual local provider");
    require(caps.at("semanticTokensProvider").at("full").at("delta") == true, "semantic delta is advertised only with its session dispatch");
    const auto uri = client.uri("hierarchy.cpp");
    const string text = "void a() { b(); }\nvoid b() {}\nstruct Base {};\nstruct Child : Base {};\n";
    client.open(uri, text, 4);
    const auto a = text.find("a()"), b = text.find("b()", text.find('\n') + 1), call = text.find("b();");
    const auto base = text.find("Base"), child = text.find("Child");
    require(client.request("textDocument/prepareCallHierarchy", at(uri, text, a)).empty(), "a source name alone never invents resolved call hierarchy evidence");
    auto facts = typed(uri, 4, Json::array({symbol(text, "a", "fn:a", 0, text.find('\n'), a),
        symbol(text, "b", "fn:b", text.find('\n') + 1, text.find('\n', b), b)}),
        Json::array({{{"identity", "type:base"}, {"name", "Base"}, {"kind", 5}, {"range", range(text, base, base+4)}},
                    {{"identity", "type:child"}, {"name", "Child"}, {"kind", 5}, {"range", range(text, child, child+5)}, {"supertypes", Json::array({"type:base"})}}}));
    facts["documents"][uri]["sourceText"] = text;
    facts["documents"][uri]["calls"] = Json::array({{{"callerId", "fn:a"}, {"calleeId", "fn:b"}, {"range", range(text, call, call+3)}}});
    // The ordinary normalized facts route must retain IDs, edges and bases.
    client.request("cx/updateFacts", {{"facts", facts}});
    const auto prepared = client.request("textDocument/prepareCallHierarchy", at(uri, text, a));
    require(prepared.size() == 1 && prepared[0]["name"] == "a", "normal fact import prepares the actual caller");
    const auto outgoing = client.request("callHierarchy/outgoingCalls", {{"item", prepared[0]}});
    require(outgoing.size() == 1 && outgoing[0]["to"]["name"] == "b" && outgoing[0]["fromRanges"][0] == range(text, call, call+3), "outgoing call comes from explicit compiler-resolved call edge");
    const auto incoming = client.request("callHierarchy/incomingCalls", {{"item", outgoing[0]["to"]}});
    require(incoming.size() == 1 && incoming[0]["from"]["name"] == "a", "incoming calls share the same source-bound relation");
    const auto types = client.request("textDocument/prepareTypeHierarchy", at(uri, text, child));
    require(types.size() == 1, "normal fact import retains explicit hierarchy type identity");
    const auto parents = client.request("typeHierarchy/supertypes", {{"item", types[0]}});
    require(parents.size() == 1 && parents[0]["name"] == "Base", "type hierarchy resolves only declared identity relations");
    require(client.request("typeHierarchy/subtypes", {{"item", parents[0]}}).size() == 1, "inverse type relation uses the same provider facts");
    client.change(uri, text, 5);
    require(client.error("callHierarchy/outgoingCalls", {{"item", prepared[0]}})["code"] == -32802, "old call items cannot query a changed snapshot");
    require(client.error("typeHierarchy/supertypes", {{"item", types[0]}})["code"] == -32802, "old type items cannot query a changed snapshot");

    const auto tokens_uri = client.uri("tokens.cpp");
    client.open(tokens_uri, "int value = 1;\n");
    const Json token_params{{"textDocument", {{"uri", tokens_uri}}}};
    const auto full = client.request("textDocument/semanticTokens/full", token_params);
    require(full.contains("resultId") && !full.at("data").empty(), "normal full request stores actual semantic tokens");
    auto delta_params = token_params; delta_params["previousResultId"] = full.at("resultId");
    const auto unchanged = client.request("textDocument/semanticTokens/full/delta", delta_params);
    require(unchanged.at("edits").empty(), "unchanged tokens produce no fabricated edit");
    client.change(tokens_uri, "int longer_value = 23;\n", 2);
    const auto delta = client.request("textDocument/semanticTokens/full/delta", delta_params);
    const auto current = client.request("textDocument/semanticTokens/full", token_params);
    require(delta.contains("edits") && apply_delta(full.at("data"), delta) == current.at("data"), "real document change yields a replayable token delta");
    delta_params["previousResultId"] = "foreign-result";
    require(client.request("textDocument/semanticTokens/full/delta", delta_params).contains("data"), "unknown token result ID falls back to a real full response");
    client.send("textDocument/didClose", token_params);
    client.open(tokens_uri, "int value = 1;\n");
    delta_params["previousResultId"] = full.at("resultId");
    require(client.request("textDocument/semanticTokens/full/delta", delta_params).contains("data"), "closed document token IDs are evicted");

    const auto lint_uri = client.uri("lifetime.cpp");
    const string source = "// \xF0\x9F\x92\xA1\nvoid f() { consume(value); }\n";
    client.open(lint_uri, source);
    const auto use = source.find("value");
    const Json report{{"format", "cx-lint-typed-facts/1"}, {"facts", Json::array({
        {{"path", u8(document_file_path(lint_uri))}, {"kind", "use-after-move"}, {"objectName", "value"},
         {"use", {{"offset", use}, {"length", std::size_t{5}}}}, {"objectWasMoved", true}, {"useIsAfterMove", true}}})}};
    client.import_facts(report);
    const auto diagnostic = client.request("textDocument/diagnostic", {{"textDocument", {{"uri", lint_uri}}}});
    require(contains_rule(diagnostic.at("items"), "cx.use-after-move"), "explicit lifetime facts reach ordinary LSP diagnostic consumption");
    bool exact = false;
    for (const auto& item : diagnostic.at("items")) if (item.value("code", string{}) == "cx.use-after-move") exact = item.at("range") == range(source, use, use+5);
    require(exact, "lifetime diagnostic uses the exact provider byte span converted to UTF-16");
    client.send("workspace/didChangeConfiguration", {{"settings", {{"cxlsp", {{"lint", {{"rules", "-cx.use-after-move"}}}}}}}});
    require(!contains_rule(client.request("textDocument/diagnostic", {{"textDocument", {{"uri", lint_uri}}}}).at("items"), "cx.use-after-move"), "existing rule configuration filters imported lifetime diagnostics");
    client.session.local_tools = native_tools();
    const auto json_uri = client.uri("unsaved.json");
    const string json_text = "{\"x\":1,\"array\":[true,false]}";
    client.send("textDocument/didOpen", {{"textDocument", {{"uri", json_uri}, {"version", 1}, {"languageId", "json"}, {"text", json_text}}}});
    const auto edits = client.request("textDocument/formatting", {{"textDocument", {{"uri", json_uri}}}, {"options", {{"tabSize", 2}, {"insertSpaces", true}}}});
    require(!edits.empty(), "normal formatting dispatch uses CXFMT JSON on the current unsaved buffer");
    const auto json_diagnostics = client.request("textDocument/diagnostic", {{"textDocument", {{"uri", json_uri}}}});
    for (const auto& item : json_diagnostics.at("items")) require(item.value("source", string{}) != "CXLINT", "JSON is not consumed by C++ lexical lint rules");
}); }
