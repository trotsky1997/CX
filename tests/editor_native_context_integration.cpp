// SPDX-License-Identifier: Apache-2.0
#include "../src/editor_cxc_facts.hpp"
#include "../src/editor_native_constraint_query.hpp"
#include "../src/editor_native_module_facts.hpp"
#include <cassert>
using namespace cx;
using namespace cx::editor;
int main() {
    Session session; session.local_provider = true; session.snapshot = 9;
    session.root = fs::absolute(path("editor-native-context-fixture"));
    const auto file = session.root / "main.cpp";
    const auto uri = document_file_uri(file);
    const string prefix = "// \xf0\x9f\x98\x80\n";
    const string text = prefix + "template<class T> T id(T x) { return x; }\n";
    const auto name = text.find("id(");
    session.documents[uri] = {{"uri", uri}, {"version", 3}, {"text", text}};
    const Json constraints{{"templateHeadKnown", true}, {"parameterCount", 1}, {"predicateKnown", false},
        {"hasDefinition", true}, {"hasTrailing", false}, {"typeConstraintCount", 0}, {"normalizationState", 0},
        {"parameters", Json::array({{{"position", 0}, {"depth", 0}, {"kind", "type"}, {"pack", false}, {"hasValueType", false}}})}};
    const Json location{{"file", u8(file)}, {"line", 2}, {"column", name - prefix.size() + 1}};
    Json observation = location;
    observation.update({{"kind", "declaration"}, {"entity", 10}, {"computed", 2}, {"declared", nullptr}, {"expected", nullptr},
        {"constraintContext", constraints}, {"callContext", {{"arityKnown", true}, {"variadic", false}, {"returnType", 1},
            {"parameters", Json::array({{{"position", 0}, {"type", 1}, {"name", "x"}}})}}}});
    Json metadata_only = location;
    metadata_only.update({{"kind", "declaration"}, {"entity", 11}, {"computed", nullptr}, {"declared", nullptr}, {"expected", nullptr}, {"constraintContext", constraints}});
    Json report{{"format", "cxc.editor-facts.v1"}, {"unit", "unit-a"}, {"columnUnit", "byte"},
        {"types", Json::array({{{"id", 1}, {"spelling", "T"}, {"kind", "template-parameter"}},
            {{"id", 2}, {"spelling", "T(T)"}, {"kind", "function"}}})},
        {"entities", Json::array({{{"id", 10}, {"name", "id"}}, {{"id", 11}, {"name", "id-declaration"}}})},
        {"observations", Json::array({observation, metadata_only})}};
    session.provider_facts = normalize_facts(cxc_type_facts(report, session.documents, session.snapshot, session.root));
    const Json point{{"textDocument", {{"uri", uri}, {"version", 3}}}, {"position", offset_position(text, name)}, {"snapshot", 9}};
    const auto actual = cxlsp_request(session, "cx/nativeConstraints", point);
    assert(actual && actual->at("status") == "ok" && actual->at("satisfiability") == "unavailable");
    bool no_fabricated_type = false, call = false;
    for (const auto& context : actual->at("contexts")) {
        no_fabricated_type = no_fabricated_type || context.at("typeId").is_null();
        call = call || context.contains("callContext");
        assert(context.at("constraintContext").at("reportUnit") == "unit-a");
        assert(context.at("range").at("start") == offset_position(text, name));
    }
    assert(no_fabricated_type && call);
    auto exact = point; exact.erase("position"); exact["reportUnit"] = "unit-a"; exact["typeId"] = "2";
    const auto tsp_extension = agent_request(session, "cx/nativeConstraints", exact);
    assert(tsp_extension.at("status") == "ok" && tsp_extension.at("contexts").size() == 1);
    exact["reportUnit"] = "unrelated-report";
    assert(native_context_query(session, exact).at("status") == "unavailable");
    auto injected = point; injected["nativeFacts"] = {{"records", Json::array()}};
    bool rejected = false; try { native_context_query(session, injected); } catch (const RpcFault&) { rejected = true; }
    assert(rejected);
    session.documents[uri]["text"] = text + " ";
    assert(native_context_query(session, point).at("status") == "unavailable");
    session.documents[uri]["text"] = text;
    auto stale = point; stale["snapshot"] = 8;
    assert(native_context_query(session, stale).at("status") == "stale");

    Session modules; modules.root = session.root; modules.snapshot = 4;
    const string module_text = "export module alpha;\nimport alpha;\n";
    modules.documents[uri] = {{"uri", uri}, {"text", module_text}, {"version", 2}};
    assert(native_module_query(modules, Json::object()).at("status") == "unavailable");
    const auto import_name = module_text.rfind("alpha");
    Json module_report{{"schema", "cxc.editor-modules.v1"}, {"workspaceRoot", u8(modules.root)}, {"snapshot", 4},
        {"documents", {{uri, {{"version", 2}, {"sourceText", module_text}}}}}, {"observations", Json::array({
            {{"kind", "module"}, {"name", "alpha"}, {"documentUri", uri}},
            {{"kind", "import"}, {"name", "alpha"}, {"documentUri", uri}, {"start", import_name}, {"end", import_name + 5}}})}};
    const auto explicit_result = agent_request(modules, "cx/nativeModuleFacts", {{"report", module_report}, {"snapshot", 4}});
    assert(explicit_result.at("status") == "ok" && explicit_result.at("cxcEmitterAvailable") == false);
    assert(explicit_result.at("documents").at(uri).at("imports").at(0).at("targetIdentity") == "alpha");
    modules.documents[uri]["version"] = 3;
    assert(native_module_query(modules, {{"report", module_report}}).at("status") == "stale");
}
