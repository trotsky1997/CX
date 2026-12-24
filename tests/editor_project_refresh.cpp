// SPDX-License-Identifier: Apache-2.0
// Existing local material is handwritten; load/disabled-refresh never runs CXC.
#include "../src/editor_cxtsp.hpp"
#include "../src/editor_project_refresh.hpp"
#include "../src/analyzer_project.hpp"
#include <cassert>
using namespace cx;
using namespace cx::editor;
int main() {
    Temp files; const auto root = files.dir;
    const auto source = root / "main.cpp";
    const auto schema = root / "generated.schema";
    const string text = "int value;\n";
    write(source, text); write(schema, "first\n");
    write(root / "cx.toml", "[package]\nname='editor-project-fixture'\nversion='0.1.0'\ncpp=23\n[analyzer]\nenabled=false\nsemantic=true\n");
    const auto uri = document_file_uri(source);
    const Json semantic{{"format", "cxc.editor-facts.v1"}, {"unit", "unit-main"}, {"columnUnit", "byte"},
        {"types", Json::array({{{"id", 1}, {"spelling", "int"}, {"kind", "integer"}}})},
        {"observations", Json::array({{{"file", "presumed.cpp"}, {"line", 40}, {"column", 9}, {"extent", "byte-range"},
            {"range", {{"file", u8(source)}, {"beginByte", 4}, {"endByte", 9}}}, {"computed", 1}, {"declared", 1}, {"expected", 1}, {"expectedContext", "initializer"}}})}};
    const Json unit{{"status", "collected"}, {"source", u8(source)}, {"compilerSource", u8(source)}, {"sourceText", text}, {"directory", u8(root)},
        {"arguments", Json::array({u8(root / "nonexistent/cxc"), "-std=c++23", "-c", u8(source), "-o", "main.o"})},
        {"imports", Json::array({"cx.core"})}, {"report", semantic}, {"inputMaterials", analyzer_input_materials(root, {u8(source), u8(schema)})}};
    const Json collection{{"format", "cx-compile-facts/1"}, {"context", {{"target", host().id}, {"profile", "debug"}, {"package", "editor-project-fixture"},
        {"inputMaterials", analyzer_input_materials(root, {u8(root / "cx.toml")})}}}, {"units", Json::array({unit})}};
    fs::create_directories(root / ".cx"); write(root / ".cx/compile_facts.json", collection.dump());
    Options options; options.protocol_directory = u8(root);
    auto session = cxtsp_session(options);
    lsp_message(session, {{"jsonrpc", "2.0"}, {"id", 1}, {"method", "initialize"}, {"params", Json::object()}});
    lsp_message(session, {{"jsonrpc", "2.0"}, {"method", "textDocument/didOpen"}, {"params", {{"textDocument", {{"uri", uri}, {"languageId", "cpp"}, {"version", 1}, {"text", text}}}}}});
    const auto selected = cxlsp_request(session, "cx/selectProjectContext", {{"target", host().id}, {"configuration", "debug"}, {"source", uri}, {"snapshot", session.snapshot}});
    assert(selected && selected->at("selected") == true);
    const auto loaded = cxlsp_request(session, "cx/loadProjectFacts", {{"snapshot", session.snapshot}, {"textDocument", {{"uri", uri}, {"version", 1}}}});
    assert(loaded && loaded->at("status") == "accepted" && loaded->at("compilerExecuted") == false);
    const Json point{{"line", 0}, {"character", 6}};
    const auto type = tsp_request(session, "typeServer/getComputedType", {{"snapshot", session.snapshot}, {"arg", {{"uri", uri}, {"range", {{"start", point}, {"end", point}}}}}});
    assert(type.at("spelling") == "int");
    const auto graph = cxlsp_request(session, "cx/nativeTypeGraph", {{"snapshot", session.snapshot}, {"typeId", 1}});
    assert(graph && !graph->at("nodes").empty());
    const auto dependencies = cxlsp_request(session, "cx/moduleDependencyContext", {{"snapshot", session.snapshot}, {"textDocument", {{"uri", uri}, {"version", 1}}}});
    assert(dependencies && dependencies->at("status") == "resolved" && dependencies->at("modules").size() == 1);
    const auto disabled = cxlsp_request(session, "cx/refreshProjectFacts", {{"snapshot", session.snapshot}, {"textDocument", {{"uri", uri}, {"version", 1}}}});
    assert(disabled && disabled->at("status") == "disabled" && disabled->at("compilerExecuted") == false);
    const auto before = session.snapshot;
    write(schema, "changed\n");
    lsp_message(session, {{"jsonrpc", "2.0"}, {"method", "workspace/didChangeWatchedFiles"}, {"params", {{"changes", Json::array({{{"uri", document_file_uri(schema)}, {"type", 2}}})}}}});
    assert(session.snapshot > before && session.provider_facts.empty() && session.analyzer_materials.empty());
}
