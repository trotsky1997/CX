// SPDX-License-Identifier: Apache-2.0
#include "../src/editor_protocol.hpp"
#include <cassert>
using namespace cx;
using namespace cx::editor;
namespace {
Json range(const string& text, std::size_t begin, std::size_t end) {
    return {{"start", offset_position(text, begin)}, {"end", offset_position(text, end)}};
}
}
int main() {
    Session session; session.local_provider = true;
    session.root = fs::absolute(path("editor-project-protocol-fixture"));
    const auto uri = document_file_uri(session.root / "main.cpp");
    const string text = "struct Box { int item; };\nList value;\n";
    session.documents[uri] = {{"uri", uri}, {"version", 4}, {"text", text}};
    session.project_context = {{"contexts", Json::array({{{"target", "app"}, {"configuration", "debug"}, {"source", uri},
        {"compileContext", {{"arguments", Json::array({"cxc", "-g", "main.cpp"})}}}}})}};
    const auto selected = cxlsp_request(session, "cx/selectProjectContext", {{"target", "app"}, {"configuration", "debug"}, {"source", uri}, {"snapshot", 0}});
    assert(selected && selected->at("selected") == true && session.snapshot == 1);
    assert(session.configuration.at("cxlsp").at("target") == "app");
    const auto repeated = cxlsp_request(session, "cx/selectProjectContext", {{"target", "app"}, {"configuration", "debug"}, {"source", uri}, {"snapshot", 1}});
    assert(repeated && repeated->at("selected") == true && session.snapshot == 1);
    session.client_capabilities = {{"textDocument", {{"documentSymbol", {{"hierarchicalDocumentSymbolSupport", true}}}}},
        {"workspace", {{"workspaceEdit", {{"documentChanges", true}}}}}};
    const auto item = text.find("item"), list = text.find("List");
    Json facts{{"format", "cx-editor-facts/1"}, {"provider", "explicit-unit-provider"}, {"snapshot", session.snapshot},
        {"documents", {{uri, {{"version", 4}, {"sourceText", text}, {"symbols", Json::array({
            {{"id", "box"}, {"name", "Box"}, {"kind", 23}, {"range", range(text, 0, 24)}, {"selectionRange", range(text, 7, 10)}},
            {{"id", "item"}, {"parentId", "box"}, {"name", "item"}, {"kind", 8}, {"range", range(text, 13, 22)}, {"selectionRange", range(text, item, item + 4)}}})},
            {"unresolvedSymbols", Json::array({{{"range", range(text, list, list + 4)}, {"origin", {{"kind", "module"}, {"name", "collections"}}}}})}}}}}};
    const auto accepted = cxlsp_request(session, "cx/updateFacts", {{"facts", facts}});
    assert(accepted && accepted->at("accepted") == true && session.snapshot == 2);
    const auto symbols = cxlsp_request(session, "textDocument/documentSymbol", {{"textDocument", {{"uri", uri}, {"version", 4}}}});
    assert(symbols && symbols->size() == 1 && symbols->at(0).at("children").at(0).at("name") == "item");
    session.local_tools.code_actions = [](const Json&, const Json&) { return Json::array({{{"title", "external action"}, {"kind", "quickfix"}}}); };
    const auto actions = cxlsp_request(session, "textDocument/codeAction", {{"textDocument", {{"uri", uri}, {"version", 4}}},
        {"range", range(text, list, list + 4)}, {"context", {{"only", Json::array({"quickfix"})}, {"diagnostics", Json::array()}}}});
    assert(actions && actions->size() == 2 && actions->at(0).at("edit").contains("documentChanges"));
    assert(actions->at(0).at("edit").at("documentChanges").at(0).at("textDocument").at("version") == 4);
    const auto caps = cxlsp_capabilities(session);
    assert(caps.at("codeActionProvider") == true && caps.at("workspace").at("fileOperations").contains("didRename"));
    const auto cleared = cxlsp_request(session, "cx/selectProjectContext", {{"target", "missing"}, {"configuration", "debug"}});
    assert(cleared && cleared->at("selected") == false && session.provider_facts.empty());
}
