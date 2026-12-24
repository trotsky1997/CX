// SPDX-License-Identifier: Apache-2.0
#include "../src/editor_cxtsp.hpp"
#include "../src/editor_cxtsp_readonly.hpp"
#include <cassert>
using namespace cx;
using namespace cx::editor;
namespace {
Json range(int begin, int end) { return {{"start", {{"line", 0}, {"character", begin}}}, {"end", {{"line", 0}, {"character", end}}}}; }
}
int main() {
    Options options; options.protocol_directory = u8(fs::absolute(path("cxtsp-native-fixture")));
    auto session = cxtsp_session(options);
    assert(session.native_tsp && session.local_provider);
    const auto initialized = lsp_message(session, {{"jsonrpc", "2.0"}, {"id", 1}, {"method", "initialize"}, {"params", Json::object()}});
    assert(initialized.at(0).at("result").at("serverInfo").at("name") == "CXTSP");
    const auto caps = cxtsp_capabilities(session).at("experimental").at("cx");
    assert(caps.at("languages") == Json::array({"cpp", "cpp2"}));
    const auto cpp = document_file_uri(session.root / "plain.cpp"), cpp2 = document_file_uri(session.root / "main.cpp2"), generated = document_file_uri(session.root / "main.cpp2.cpp");
    const string cpp_text = "int plain = 1;\n", cpp2_text = "x: int = 1;\n", generated_text = "int x = 1;\n";
    session.documents[cpp] = {{"uri", cpp}, {"version", 2}, {"text", cpp_text}, {"languageId", "cpp"}};
    session.documents[cpp2] = {{"uri", cpp2}, {"version", 3}, {"text", cpp2_text}, {"languageId", "cpp2"}};
    session.documents[generated] = {{"uri", generated}, {"version", 4}, {"text", generated_text}, {"languageId", "cpp"}};
    Json type{{"kind", "cx.native-type/1"}, {"provider", "cxc"}, {"spelling", "int"}, {"reportUnit", "actual-unit"}, {"reportTypeId", 7}, {"origin", "cxc.editor-facts.v1"}};
    const auto observation = [&](int at) { return Json{{"range", range(at, at)}, {"computed", type}, {"declared", type}, {"expected", type}}; };
    session.provider_facts = normalize_facts({{"format", "cx-editor-facts/1"}, {"provider", "cxc"}, {"language", "cpp"}, {"snapshot", session.snapshot},
        {"documents", {{cpp, {{"version", 2}, {"sourceText", cpp_text}, {"language", "cpp"}, {"types", Json::array({observation(4)})}}},
            {cpp2, {{"version", 3}, {"sourceText", cpp2_text}, {"language", "cpp2"}, {"types", Json::array()}}},
            {generated, {{"version", 4}, {"sourceText", generated_text}, {"language", "cpp"}, {"types", Json::array({observation(4)})}}}}},
        {"sourceMaps", Json::array({{{"generatedUri", generated}, {"originalUri", cpp2}, {"generatedRange", range(4, 5)}, {"originalRange", range(0, 1)}}})}});
    session.facts = session.provider_facts;
    const auto query = [&](const string& uri, const Json& target) { return Json{{"snapshot", session.snapshot}, {"arg", {{"uri", uri}, {"range", target}}}}; };
    for (const auto* method : {"typeServer/getComputedType", "typeServer/getDeclaredType", "typeServer/getExpectedType"}) {
        assert(tsp_request(session, method, query(cpp, range(4, 4))).at("reportTypeId") == 7);
        const auto mapped = tsp_request(session, method, query(cpp2, range(0, 0)));
        assert(mapped.at("kind") == "cx.native-type/1" && mapped.at("sourceMapping").at("originalUri") == cpp2);
    }
    const auto snapshot = cxlsp_request(session, "cx/typeSnapshot", {{"snapshot", session.snapshot}, {"textDocument", {{"uri", cpp2}, {"version", 3}}}, {"range", range(0, 0)}});
    assert(snapshot && snapshot->at("provider") == "cxtsp" && snapshot->at("computedType").at("spelling") == "int");
    assert(tsp_request(session, "typeServer/getComputedType", query(cpp2, range(1, 1))).is_null());
    session.documents[generated]["version"] = 5;
    assert(tsp_request(session, "typeServer/getComputedType", query(cpp2, range(0, 0))).is_null());
    bool python = false;
    try { tsp_request(session, "typeServer/getPythonSearchPaths", Json::object()); } catch (const RpcFault&) { python = true; }
    assert(python);
    python = false;
    try { cxlsp_request(session, "cx/updatePythonTypeRecords", Json::object()); } catch (const RpcFault&) { python = true; }
    assert(python);
    session.documents[cpp]["text"] = cpp_text + " ";
    assert(tsp_request(session, "typeServer/getComputedType", query(cpp, range(4, 4))).is_null());
    auto loaded = cxtsp_session(options); loaded.snapshot = 12;
    loaded.provider_facts = normalize_facts({{"format", "cx-editor-facts/1"}, {"provider", "cxc"}, {"language", "cpp"}, {"snapshot", 12},
        {"documents", {{cpp, {{"version", 2}, {"sourceText", cpp_text}, {"language", "cpp"}, {"types", Json::array({observation(4)})}}}}}});
    loaded.facts = loaded.provider_facts;
    lsp_message(loaded, {{"jsonrpc", "2.0"}, {"id", 1}, {"method", "initialize"}, {"params", Json::object()}});
    lsp_message(loaded, {{"jsonrpc", "2.0"}, {"method", "textDocument/didOpen"}, {"params", {{"textDocument", {{"uri", cpp}, {"version", 2}, {"text", cpp_text}, {"languageId", "cpp"}}}}}});
    assert(loaded.snapshot == 14 && loaded.provider_facts.at("snapshot") == 14);
    assert(tsp_request(loaded, "typeServer/getComputedType", {{"snapshot", loaded.snapshot}, {"arg", {{"uri", cpp}, {"range", range(4, 4)}}}}).at("spelling") == "int");
    CxtspReadonlyFactory publication(loaded);
    auto reader=publication.connect();
    auto other=publication.connect();
    const auto init=lsp_message(reader,{{"jsonrpc","2.0"},{"id",10},{"method","initialize"},{"params",Json::object()}});
    assert(init.at(0).at("result").at("capabilities").at("experimental").at("cx").at("readOnlySnapshot")==true);
    assert(reader.snapshot==loaded.snapshot&&!other.initialized);
    const auto denied=lsp_message(reader,{{"jsonrpc","2.0"},{"id",11},{"method","cx/updateFacts"},{"params",Json::object()}});
    assert(denied.at(0).contains("error"));
    const auto response=lsp_message(reader,{{"jsonrpc","2.0"},{"id",12},{"method","typeServer/getComputedType"},{"params",{{"snapshot",reader.snapshot},{"arg",{{"uri",cpp},{"range",range(4,4)}}}}}});
    assert(response.at(0).at("result").at("spelling")=="int");
}
