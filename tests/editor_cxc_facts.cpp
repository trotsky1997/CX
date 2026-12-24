// SPDX-License-Identifier: Apache-2.0
#include "editor_advanced_test.hpp"
#include "../src/editor_cxc_facts.hpp"
#include "../src/editor_signature_from_facts.hpp"
#include "../src/cxlint_typed_rules.hpp"
using namespace cx;
using namespace cx::editor;
using namespace cx::editor::test;
int main() { return run([] {
    const auto file = fs::current_path() / "reported.cpp";
    const auto uri = document_file_uri(file);
    const string text = "void publish(int);\nvoid f() { publish(\"bad\"); }\n";
    const Json documents = {{uri, {{"version", 7}, {"text", text}}}};
    const auto row = conversion(u8(file), 2, 20, 24);
    const auto facts = cxc_type_facts(Json::array({row}), documents, 9);
    require(facts["format"] == "cx-editor-facts/1" && facts["provider"] == "cxc", "real record schema has actual CXC provenance");
    const auto& type = facts["documents"][uri]["types"].front();
    require(type["computed"]["spelling"] == "const char*" && type["expected"]["spelling"] == "int", "conversion facts remain actual and expected types");
    require(type["declared"].is_null(), "conversion does not manufacture declared types");
    const auto begin = text.find("\"bad\"");
    require(type["range"] == range(text, begin, begin+5), "byte highlight uses exact provided text");
    auto no_span = row; no_span.erase("end");
    const auto unknown = cxc_type_facts(no_span, documents, 10);
    require(unknown["documents"][uri]["types"].empty() && !unknown["limitations"].empty(), "unknown end stays unavailable");
    Json overload = {{"schema", "cxc.overload.v1"}, {"kind", "resolution"}, {"event", 1}, {"location", row["location"]},
        {"outcome", "selected"}, {"candidates", Json::array({{{"name", "publish"}, {"signature", "int publish(int)"}, {"selected", true}, {"viability", "viable"}}})}};
    const auto observed = cxc_type_facts(overload, documents, 11);
    require(observed["overloads"].size() == 1 && observed["documents"][uri]["types"].empty(), "signature text is not parsed into inferred types");
    require(observed["documents"][uri]["symbols"].empty(), "overload signatures cannot create stable symbol ids");
    const string call_text = "void f(){consume(1);}";
    const auto call_at = call_text.find("consume");
    Json call_report = {{"format","cxc.editor-facts.v1"},{"unit","direct-call-unit"},{"columnUnit","byte"},
        {"types",Json::array({Json{{"id",1u},{"spelling","int"}},Json{{"id",2u},{"spelling","void"}}})},
        {"entities",Json::array({Json{{"id",9u},{"name","consume"}}})},
        {"observations",Json::array({Json{{"file",u8(file)},{"line",1u},{"column",call_at+1},
            {"kind","expression"},{"computed",2u},{"entity",9u},{"callContext",{{"returnType",2u},
            {"arityKnown",true},{"variadic",false},{"parameters",Json::array({Json{{"position",0u},{"type",1u},{"name","amount"}}})}}}}})}};
    auto call_facts = cxc_type_facts(call_report, Json{{uri,{{"version",8},{"text",call_text}}}}, 10);
    const auto call_signature = signature_from_facts(call_facts["documents"][uri],call_text,call_at,"consume",0);
    require(call_signature["signatures"][0]["label"]=="void consume(int amount)",
        "current explicit selected call context preserves native parameter type and name");
    const string semantic_text = "const char* marker = \"😀\"; int value = 1;\n";
    const auto offset = semantic_text.find("value");
    Json semantic = {{"format", "cxc.editor-facts.v1"}, {"unit", u8(file)}, {"columnUnit", "byte"},
        {"types", Json::array({{{"id", 1}, {"spelling", "int"}, {"kind", "integer"}}})},
        {"entities", Json::array({{{"id", 7}, {"name", "value"}}})},
        {"observations", Json::array({{{"file", u8(file)}, {"line", 1}, {"column", offset+1}, {"kind", "declaration"},
            {"computed", 1}, {"declared", 1}, {"expected", nullptr}, {"name", "value"}, {"entity", 7}}})}};
    const Json semantic_documents = {{uri, {{"version", 9}, {"text", semantic_text}}}};
    const auto native_report = cxc_type_facts(semantic, semantic_documents, 12);
    const auto& point = native_report["documents"][uri]["types"].front();
    require(point["range"]["start"] == point["range"]["end"] && point["range"]["start"]["character"] == offset-2,
        "real one-based byte point converts to a UTF-16 point after a non-BMP character");
    require(point["declared"]["spelling"] == "int" && point["expected"].is_null(), "only actual report type ids are populated");
    require(native_report["documents"][uri]["symbols"].empty(), "a name/entity point does not create a rename range or stable identity");
    require(point["cx"]["entity"]["reportEntityId"]==7 && point["cx"]["entity"]["identityScope"]=="report", "entity identity stays in the source report");
    require(point["cx"]["declarations"][0]["range"]==point["range"], "native declaration retains exact source point");
    {
        Client client;
        const auto declaration_file=fs::current_path()/"entity-points.cpp";
        const auto declaration_uri=document_file_uri(declaration_file);
        const string declaration_text="int value = 3; int f() { return value; }\n";
        const auto first=declaration_text.find("value"), second=declaration_text.rfind("value");
        client.open(declaration_uri,declaration_text,1);
        Json report={{"format","cxc.editor-facts.v1"},{"unit","entity-fixture"},{"columnUnit","byte"},
            {"types",Json::array({Json{{"id",1},{"spelling","int"}}})},
            {"entities",Json::array({Json{{"id",7},{"name","value"}}})},
            {"observations",Json::array({Json{{"file",u8(declaration_file)},{"line",1},{"column",first+1},{"kind","declaration"},{"declared",1},{"entity",7}},
                Json{{"file",u8(declaration_file)},{"line",1},{"column",second+1},{"kind","expression"},{"computed",1},{"entity",7}}})}};
        client.import_facts(report);
        const auto declared=client.request("textDocument/declaration",at(declaration_uri,declaration_text,second));
        bool exact=false;
        for (const auto& location:declared) if (location["uri"]==declaration_uri && location["range"]==range(declaration_text,first,first)) exact=true;
        require(exact,"real report-local declaration navigation returns its source point");
    }
    semantic["types"][0]["spelling"] = "long";
    require(cxc_type_facts(semantic, semantic_documents, 13)["documents"][uri]["types"][0]["computed"]["spelling"] == "long",
        "type ids are local to their supplied report");
    semantic["observations"][0]["column"] = semantic_text.find("😀")+2;
    require(cxc_type_facts(semantic, semantic_documents, 14)["documents"].empty(), "a point inside UTF-8 is not rounded to a fake location");
    semantic["observations"][0]["column"] = offset+1;
    semantic["observations"][0]["expected"] = 999;
    const auto missing = cxc_type_facts(semantic, semantic_documents, 15);
    require(missing["documents"][uri]["types"][0]["expected"].is_null() && missing["documents"][uri]["types"][0]["computed"]["spelling"] == "long",
        "an unknown expected id stays unavailable while its actual computed id remains usable");
    semantic["observations"][0]["file"] = "reported.cpp";
    require(cxc_type_facts(semantic, semantic_documents, 16)["documents"].empty(), "relative files do not guess a working directory");
    require(cxc_type_facts(semantic, semantic_documents, 16, file.parent_path())["documents"].contains(uri),
        "an explicit compiler directory resolves a relative source path to its current binding");
    semantic["observations"][0]["file"] = u8(file.parent_path()/"other"/"reported.cpp");
    require(cxc_type_facts(semantic, semantic_documents, 17)["documents"].empty(), "same basename in another directory is not the bound source");
    const string crlf_text = "int first;\r\nint second;\r\n";
    semantic["observations"][0]["file"] = u8(file);
    semantic["observations"][0]["line"] = 2;
    semantic["observations"][0]["column"] = 5;
    const Json crlf_documents = {{uri, {{"version", 10}, {"text", crlf_text}}}};
    const auto crlf_facts = cxc_type_facts(semantic, crlf_documents, 18);
    require(crlf_facts["documents"][uri]["types"][0]["range"]["start"] == Json{{"line", 1}, {"character", 4}},
        "source byte columns on the next CRLF line map to its actual UTF-16 line");
    semantic["observations"][0]["line"] = 1;
    semantic["observations"][0]["column"] = 12;
    require(cxc_type_facts(semantic, crlf_documents, 19)["documents"].empty(), "a byte inside CRLF does not produce a rounded line position");
    const auto narrow_file=fs::current_path()/"narrowed.cpp";
    const auto narrow_uri=document_file_uri(narrow_file);
    const string narrow_text="int input = 300; double wide = 1.0; double real = 2.5;\r\n"
        "const char* banner = \"😀\"; unsigned char a = input; float b = wide; int c = real; int plain = 0;\r\n";
    const auto second=narrow_text.find('\n')+1;
    const auto integer_at=narrow_text.find("input;",second), width_at=narrow_text.find("wide;",second),
        domain_at=narrow_text.find("real;",second), plain_at=narrow_text.find("plain",second);
    const auto narrowing=[&](std::size_t at,unsigned from,unsigned to,const char* kind) {
        return Json{{"file",u8(narrow_file)},{"line",2},{"column",at-second+1},{"kind","expression"},
            {"computed",from},{"declared",nullptr},{"expected",nullptr},
            {"conversion",{{"kind",kind},{"destination",to}}}};
    };
    Json narrow_report={{"format","cxc.editor-facts.v1"},{"unit",u8(narrow_file)},{"columnUnit","byte"},
        {"types",Json::array({{{"id",1u},{"spelling","int"},{"kind","integer"}},
            {{"id",2u},{"spelling","unsigned char"},{"kind","integer"}},
            {{"id",3u},{"spelling","double"},{"kind","floating"}},{{"id",4u},{"spelling","float"},{"kind","floating"}}})},
        {"observations",Json::array({narrowing(integer_at,1,2,"integer-range-exclusion"),
            narrowing(width_at,3,4,"float-width-reduction"),narrowing(domain_at,3,1,"float-to-int-domain"),
            {{"file",u8(narrow_file)},{"line",2},{"column",plain_at-second+1},{"kind","declaration"},
                {"computed",1u},{"declared",1u},{"expected",nullptr},{"name","plain"}}})}};
    const Json narrow_bindings={{narrow_uri,{{"text",narrow_text},{"version",4}}}};
    const auto imported_narrow=cxc_type_facts(narrow_report,narrow_bindings,20);
    const auto& imported_document=imported_narrow["documents"][narrow_uri];
    require(imported_document["types"].size()==4 && imported_document["types"][3]["declared"]["spelling"]=="int",
        "conversion import retains existing non-conversion native observations");
    Json lowir={{"schema","cxc.gpu-stage.v1"},{"factsSchema","cxc.lowir-facts.v1"},
        {"functions",Json::array({Json{{"localInitialization",{{"status","computed"},{"advisory",true},
            {"diagnostics",Json::array({Json{{"source",u8(narrow_file)},{"columnUnit","byte"},{"line",std::uint64_t{2}},
                {"column",std::uint64_t{integer_at-second+1}},{"slotName","input"}}})}}}}})}};
    const auto lowir_import=cxc_type_facts(lowir,narrow_bindings,21);
    const auto& lowir_diag=lowir_import["documents"][narrow_uri]["diagnostics"].front();
    require(lowir_diag["code"]=="cx.uninitialized-local" && lowir_diag["source"]=="CXLINT" && lowir_diag["range"]==range(narrow_text,integer_at,integer_at),"shared CXLINT LowIR advisory diagnostic");
    Json bundled = {{"format","cx-compile-facts/1"},{"units",Json::array()}};
    Json entry = {{"status","collected"},{"source",u8(narrow_file)},
        {"directory",u8(narrow_file.parent_path())},{"sourceText",narrow_text},{"report",lowir}};
    bundled["units"].push_back(entry);
    bundled["units"].push_back(entry);
    const auto combined=cxc_type_facts(bundled,narrow_bindings,22);
    require(combined["documents"][narrow_uri]["diagnostics"].size()==1 &&
        combined["documents"][narrow_uri]["diagnostics"].front()==lowir_diag,
        "combined native build facts preserve and deduplicate source-bound diagnostics");
    bundled["units"][0]["sourceText"]="old content";
    bundled["units"][1]["sourceText"]="old content";
    require(cxc_type_facts(bundled,narrow_bindings,23)["documents"].empty(),
        "source changes make persisted native facts unavailable until collected again");
    const auto& diagnostics=imported_document["diagnostics"];
    require(diagnostics.size()==3,"only actual three classified narrowing conversions produce CXLINT diagnostics");
    const std::vector<lint::TypedFact> shared_facts={
        lint::NarrowingFact{{integer_at,0},"int","unsigned char",true},
        lint::NarrowingFact{{width_at,0},"double","float",true},
        lint::NarrowingFact{{domain_at,0},"double","int",true}};
    const auto shared_findings=lint::typed_rule_findings(narrow_text,shared_facts);
    for(std::size_t index=0;index<diagnostics.size();++index) {
        require(diagnostics[index]["source"]=="CXLINT" && diagnostics[index]["code"]==shared_findings[index].rule &&
            diagnostics[index]["message"]==shared_findings[index].message && diagnostics[index]["severity"]==2 &&
            shared_findings[index].severity==lint::Severity::warning,"editor diagnostics use the actual shared typed rule severity and message");
        require(diagnostics[index]["range"]==range(narrow_text,shared_findings[index].offset,shared_findings[index].offset) &&
            diagnostics[index]["data"]["rangeMeaning"]=="compiler-source-point","zero-length UTF-16 point is preserved without guessing expression length");
    }
    require(diagnostics[0]["data"]["destinationTypeId"]==2u && imported_document["types"][0]["expected"].is_null(),
        "conversion destination remains explicit provenance and does not fabricate an expected TSP type");
    auto isolated=narrow_report;
    isolated["observations"]=Json::array({narrow_report["observations"][0]});
    isolated["observations"][0]["conversion"]["kind"]="unclassified";
    require(cxc_type_facts(isolated,narrow_bindings,21)["documents"][narrow_uri]["diagnostics"].empty(),
        "type spelling or an unknown conversion kind is not a narrowing proof");
    isolated["observations"][0]["conversion"]={{"kind","integer-range-exclusion"},{"destination",999u}};
    const auto missing_destination=cxc_type_facts(isolated,narrow_bindings,22);
    require(missing_destination["documents"][narrow_uri]["diagnostics"].empty() &&
        missing_destination["documents"][narrow_uri]["types"][0]["computed"]["spelling"]=="int",
        "missing destination id cannot produce a lint diagnostic or remove a valid computed type");
    isolated["observations"][0]["conversion"]["destination"]=2u;
    isolated["observations"][0]["file"]=u8(narrow_file.parent_path()/"other"/"narrowed.cpp");
    require(cxc_type_facts(isolated,narrow_bindings,23)["documents"].empty(),"same-name unbound files cannot receive a conversion diagnostic");
    isolated["observations"][0]["file"]=u8(narrow_file);
    isolated["observations"][0]["column"]=narrow_text.find("😀")-second+2;
    require(cxc_type_facts(isolated,narrow_bindings,24)["documents"].empty(),"UTF-8 continuation bytes cannot become diagnostic points");

    Client editor;
    editor.open(narrow_uri,"int before = 0;\n",3);
    editor.change(narrow_uri,narrow_text,4);
    editor.import_facts(narrow_report);
    const auto count_lint=[](const Json& items) {
        std::size_t count=0;
        for(const auto& diagnostic:items) if(diagnostic.value("source",string{})=="CXLINT" &&
            diagnostic.value("code",string{})=="cx.narrowing-conversion") ++count;
        return count;
    };
    bool pushed=false;
    for(const auto& notification:editor.last) if(notification.value("method",string{})=="textDocument/publishDiagnostics" &&
        notification["params"]["uri"]==narrow_uri && count_lint(notification["params"]["diagnostics"])==3) pushed=true;
    require(pushed,"normal import publishes the shared diagnostics for the exact current unsaved binding");
    const auto pull=[&] { return editor.request("textDocument/diagnostic",{{"textDocument",{{"uri",narrow_uri}}}})["items"]; };
    require(count_lint(pull())==3,"ordinary LSP diagnostic pull sees the same imported CXLINT findings");
    const auto computed_query=[&] {
        return editor.request("typeServer/getComputedType",{{"snapshot",editor.session.snapshot},
            {"arg",{{"uri",narrow_uri},{"range",range(narrow_text,integer_at,integer_at)}}}});
    };
    const auto configure_lint=[&](Json value) {
        Json settings=Json::object(); settings["cxlsp"]={{"lint",std::move(value)}};
        editor.send("workspace/didChangeConfiguration",{{"settings",settings}});
    };
    configure_lint({{"enabled",false}});
    require(count_lint(pull())==0 && computed_query()["spelling"]=="int",
        "disabling lint hides diagnostics while preserving the bound TSP type report");
    configure_lint({{"enabled",true},{"rules","-cx.narrowing-conversion"}});
    require(count_lint(pull())==0,"explicit shared rule exclusion controls imported typed diagnostics");
    configure_lint({{"rules","cx.narrowing-conversion"}});
    require(count_lint(pull())==3 && computed_query()["spelling"]=="int",
        "re-enabling the rule republishes stored current facts without a compiler rerun or a fabricated type");
    configure_lint(false);
    require(count_lint(pull())==0,"boolean lint off follows the same existing settings path");
    configure_lint(true);
    require(count_lint(pull())==3,"boolean lint on restores explicit current conversion diagnostics");
    editor.change(narrow_uri,narrow_text+" ",5);
    require(count_lint(pull())==0,"a later document edit cannot retain old narrowing diagnostics");
}); }

