// SPDX-License-Identifier: Apache-2.0
#include "../src/editor_analyzer.hpp"
#include "../src/editor_cxtsp.hpp"
#include "../src/editor_tsp_import.hpp"
#include <cassert>
using namespace cx;
using namespace cx::editor;
int main() {
    Options options; options.protocol_directory = u8(fs::absolute(path("editor-analyzer-fixture")));
    auto session = cxtsp_session(options); session.initialized = true;
    const auto file = session.root / "main.cpp";
    const auto uri = document_file_uri(file);
    const string text = "int value = 1;\n";
    session.documents[uri] = {{"uri", uri}, {"text", text}, {"version", 4}, {"languageId", "cpp"}};
    assert(editor_analyzer_request(session,"cx/analyzerCapabilities",Json::object()).at("enabled")==true);
    session.configuration["cxlsp"]["analyzer"] = {{"enabled", false}};
    assert(editor_analyzer_request(session, "cx/analyze", Json::object()).at("status") == "disabled");
    session.configuration["cxlsp"]["analyzer"] = {{"enabled", true}};
    Json report{{"format", "cxc.editor-facts.v1"}, {"unit", "unit-a"}, {"columnUnit", "byte"},
        {"types", Json::array({{{"id", 1}, {"spelling", "int"}, {"kind", "integer"}}})},
        {"observations", Json::array({{{"file", u8(file)}, {"line", 1}, {"column", 5}, {"computed", 1}, {"declared", 1}, {"expected", 1}, {"expectedContext", "initializer"}, {"extent","byte-range"}, {"range",{{"file",u8(file)},{"beginByte",4},{"endByte",9}}}}})}};
    const auto imported = import_tsp_type_facts(session, report, session.documents, session.snapshot, session.root);
    assert(imported.ok && session.analyzer_materials.size() == 1);
    const auto current = session.snapshot;
    const Json point{{"line", 0}, {"character", 4}};
    const Json range{{"start", point}, {"end", point}};
    const auto query = cxlsp_request(session, "cx/analyzerQuery", {{"textDocument", {{"uri", uri}, {"version", 4}}}, {"position", point}, {"snapshot", current}});
    assert(query && query->at("status") == "available" && query->at("observations")[0]["computed"]["spelling"] == "int");
    const auto expected = tsp_request(session, "typeServer/getExpectedType", {{"snapshot", current}, {"arg", {{"uri", uri}, {"range", range}}}});
    assert(expected.at("kind") == "cx.native-type/1" && expected.at("expectedContext") == "initializer");
    const auto result = agent_request(session, "cx/analyze", {{"snapshot", current}});
    assert(result.at("engine") == "CxAanalyzer" && result.at("compilerAnalyses").size() == 1);
    assert(result.at("compilerAnalyses")[0]["observations"][0]["expected"]["expectedContext"] == "initializer");
    const auto capabilities = agent_request(session, "cx/analyzerCapabilities", Json::object());
    assert(capabilities.at("readOnly") == true && capabilities.at("fullCppChecker") == false);
    lsp_message(session, {{"jsonrpc", "2.0"}, {"method", "textDocument/didChange"}, {"params", {{"textDocument", {{"uri", uri}, {"version", 5}}}, {"contentChanges", Json::array({{{"text", text + " "}}})}}}});
    assert(session.snapshot > current && session.analyzer_materials.empty());
    bool stale = false;
    try { agent_request(session, "cx/analyze", {{"snapshot", current}}); } catch (const RpcFault& fault) { stale = fault.code == -32802; }
    assert(stale);
}
