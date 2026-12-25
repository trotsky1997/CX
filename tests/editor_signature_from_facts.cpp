#include "../src/editor_signature_from_facts.hpp"
#include <cassert>
int main() {
    using namespace cx;
    using namespace cx::editor;
    const string source="sum(1,2)";
    Json type={{"provider","cxc"},{"typeKindName","function"},{"elementSpelling","int"},
        {"parameterSpellings",Json::array({"int","long"})},{"variadic",false}};
    Json range={{"start",offset_position(source,0)},{"end",offset_position(source,0)}};
    Json facts={{"types",Json::array({{{"range",range},{"declared",type}}})}};
    auto result=signature_from_facts(facts,source,0,"sum",1);
    assert(result["signatures"][0]["label"]=="int sum(int, long)");
    assert(result["activeParameter"]==1);
    assert(signature_from_facts(facts,source,2,"sum",1).is_null());
    // The importer can keep a function type with unresolved return spelling,
    // while other reported type observations remain independently usable.
    auto unknown = type;
    unknown["elementSpelling"] = "";
    facts["types"][0]["declared"] = unknown;
    assert(signature_from_facts(facts,source,0,"sum",1).is_null());
    facts["types"][0]["computed"] = type;
    result=signature_from_facts(facts,source,0,"sum",1);
    assert(result["signatures"].size()==1);
    assert(result["signatures"][0]["label"]=="int sum(int, long)");
    assert(result["activeParameter"]==1);
    facts["types"][0]["computed"] = unknown;
    assert(signature_from_facts(facts,source,0,"sum",1).is_null());
    facts["types"][0]["computed"]["elementSpelling"] = nullptr;
    assert(signature_from_facts(facts,source,0,"sum",1).is_null());
    facts["types"][0]["computed"]["elementSpelling"] = "void";
    facts["types"][0]["computed"]["parameterSpellings"] = Json::array();
    result=signature_from_facts(facts,source,0,"sum",0);
    assert(result["signatures"][0]["label"]=="void sum()");
    assert(!result.contains("activeParameter"));

    Json call = {{"arityKnown", true}, {"returnType", {{"cppSpelling", ""}, {"spelling", "int"}}},
        {"parameters", Json::array({
            {{"type", {{"cppSpelling", "long"}, {"spelling", "legacy"}}}, {"name", "left"}},
            {{"type", {{"cppSpelling", nullptr}, {"spelling", "short"}}}}
        })}};
    facts["types"] = Json::array({{{"range",range},{"cx",{{"callContext",call}}}}});
    result=signature_from_facts(facts,source,0,"sum",1);
    assert(result["signatures"][0]["label"]=="int sum(long left, short)");
    assert(result["activeParameter"]==1);
    assert(result["signatures"][0]["documentation"]=="CXC selected direct call");
    auto& context = facts["types"][0]["cx"]["callContext"];
    context["returnType"]["cppSpelling"] = "void";
    context["returnType"]["spelling"] = nullptr;
    assert(signature_from_facts(facts,source,0,"sum",0)["signatures"][0]["label"]=="void sum(long left, short)");
    context["parameters"][1]["type"]["spelling"] = "";
    assert(signature_from_facts(facts,source,0,"sum",0).is_null());
}
