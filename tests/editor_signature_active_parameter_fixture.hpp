// SPDX-License-Identifier: Apache-2.0
#pragma once
#include "editor_signature_from_facts.hpp"

namespace cx::editor::test {
struct NativeSignatureActiveParameterFixture {
    const string uri = "file:///active-parameter.cpp", source = "sum(1,2,3)";
    const Json extent{{"start", offset_position(source,0)}, {"end",offset_position(source,0)}};
    Json normalized;
    static Json function(const Json& spellings) {
        return {{"provider","cxc"},{"typeKindName","function"},{"elementSpelling","int"},
                {"parameterSpellings",spellings}};
    }
    NativeSignatureActiveParameterFixture() {
        const Json raw{{"format","cx-editor-facts/1"},{"provider","cxc"},{"documents",{{uri,{
            {"version",1},{"sourceText",source},{"types",Json::array({
                {{"range",extent},{"declared",function(Json::array({"int"}))}},
                {{"range",extent},{"computed",function(Json::array({"int","long","double"}))}},
                {{"range",extent},{"computed",function(Json::array())}}
            })}
        }}}}};
        normalized=normalize_facts(raw)["documents"][uri];
    }
    Json capabilities(const Json& value) const {
        return {{"textDocument",{{"signatureHelp",{{"signatureInformation",{{"activeParameterSupport",value}}}}}}}};
    }
    Json query(const Json& supported, unsigned active) const {
        auto result=signature_from_facts(normalized,source,0,"sum",active);
        return adapt_native_signature_active_parameters(std::move(result),active,capabilities(supported));
    }
};
}
