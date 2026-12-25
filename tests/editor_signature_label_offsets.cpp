// SPDX-License-Identifier: Apache-2.0
#include "editor_signature_label_offsets_fixture.hpp"
#include <cassert>
using namespace cx;
using namespace cx::editor;
using namespace cx::editor::test;
int main() {
    SignatureLabelOffsetsFixture f;
    const auto text=f.query(false), rich=f.query(true);
    assert(text["signatures"][0]["label"]=="Σ sum(𝕋, 𝕋, ...)");
    assert(rich["signatures"][0]["label"]==text["signatures"][0]["label"]);
    assert(text["signatures"][0]["parameters"]==Json::array({{{"label","𝕋"}},{{"label","𝕋"}},{{"label","..."}}}));
    assert(rich["signatures"][0]["parameters"]==Json::array({{{"label",Json::array({6,8})}},
        {{"label",Json::array({10,12})}},{{"label",Json::array({14,17})}}}));
    assert(rich["activeParameter"]==text["activeParameter"]&&rich["activeSignature"]==text["activeSignature"]);
    assert(f.query("true")==text);
    const Json call{{"arityKnown",true},{"returnType",{{"spelling","int"}}},
        {"parameters",Json::array({{{"type",{{"spelling","int"}}},{"name","x"}},
                                   {{"type",{{"spelling","int"}}},{"name","x"}}})}};
    auto direct=f.normalized;
    direct["types"][0].erase("declared");
    direct["types"][0]["cx"]={{"callContext",call}};
    const auto named=signature_from_facts(direct,f.source,0,"sum",1,true);
    assert(named["signatures"][0]["label"]=="int sum(int x, int x)");
    assert(named["signatures"][0]["parameters"]==Json::array({{{"label",Json::array({8,13})}},{{"label",Json::array({15,20})}}}));
    Json overloads={{"overloads",Json::array({{{"range",f.extent},{"name","sum"},{"type",f.function},{"selected",true}}})}};
    const auto overload=signature_from_overloads(overloads,f.source,0,"sum",1,f.function,true);
    assert(overload["signatures"][0]["parameters"]==rich["signatures"][0]["parameters"]);
}
