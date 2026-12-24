// SPDX-License-Identifier: Apache-2.0
#include "editor_advanced_test.hpp"
using namespace cx;
using namespace cx::editor;
using namespace cx::editor::test;
namespace {
const Json& document(const Json& report, const string& uri) {
    for (const auto& item : report.at("items")) if (document_uri_key(item.at("uri").get<string>()) == document_uri_key(uri)) return item;
    throw std::runtime_error("workspace report omitted a known document");
}
Json previous(const Json& report) {
    Json result = Json::array();
    for (const auto& item : report.at("items")) result.push_back({{"uri", item.at("uri")}, {"value", item.at("resultId")}});
    return {{"identifier", "cxlsp"}, {"previousResultIds", result}};
}
bool has_rule(const Json& report, const char* rule) {
    for (const auto& item : report.at("items")) if (item.value("code", string{}) == rule) return true;
    return false;
}
}
int main() { return run([] {
    Client client; client.session.local_tools = native_tools();
    const auto a = client.uri("workspace.cpp"), b = client.uri("workspace.json");
    client.open(a, "int value = 1;  \n");
    client.send("textDocument/didOpen", {{"textDocument", {{"uri", b}, {"languageId", "json"}, {"version", 1}, {"text", "{\"x\":[1,]}"}}}});
    const auto first = client.request("workspace/diagnostic", {{"identifier", "cxlsp"}});
    require(first.at("items").size() == 2, "workspace pull reports the two actual open documents");
    require(document(first, a).at("kind") == "full" && has_rule(document(first, a), "cx.style.trailing-whitespace"), "workspace pull reuses actual CXLINT diagnostic consumption");
    require(has_rule(document(first, b), "json.syntax"), "workspace pull reuses actual CXFMT JSON diagnostics");
    const auto unchanged = client.request("workspace/diagnostic", previous(first));
    for (const auto& row : unchanged.at("items")) require(row.at("kind") == "unchanged" && !row.contains("items"), "matching returned result IDs produce actual unchanged reports");
    client.change(a, "int value = 1;\n", 2);
    const auto changed = client.request("workspace/diagnostic", previous(first));
    require(document(changed, a).at("kind") == "full" && document(changed, a).at("version") == 2 && document(changed, a).at("items").empty(), "editing a document returns its current cleared diagnostics");
    client.send("textDocument/didClose", {{"textDocument", {{"uri", b}}}});
    const auto closed = client.request("workspace/diagnostic", previous(changed));
    require(document(closed, b).at("kind") == "full" && document(closed, b).at("version").is_null() && document(closed, b).at("items").empty(), "a previously reported closed document actively clears client diagnostics");
    const auto still_closed = client.request("workspace/diagnostic", previous(closed));
    require(document(still_closed, b).at("kind") == "unchanged", "known empty closed report supports a genuine unchanged response");
    require(client.error("workspace/diagnostic", {{"identifier", "other-provider"}})["code"] == -32602, "unknown provider identifiers are explicit errors");
    require(client.error("workspace/diagnostic", {{"previousResultIds", Json::array({{{"uri", a}, {"value", "one"}}, {{"uri", a}, {"value", "two"}}})}})["code"] == -32602, "conflicting previous IDs are not selected arbitrarily");
    const auto caps = cxlsp_capabilities(client.session);
    require(caps.at("diagnosticProvider").at("workspaceDiagnostics") == true &&
        caps.at("experimental").at("cx").at("workspaceDiagnostics").at("unopenedAnalysis") == false, "advertised workspace diagnostics retain their actual analysis scope");
    client.request("shutdown");
    require(client.session.workspace_diagnostic_results.empty(), "shutdown releases workspace result state");
}); }
