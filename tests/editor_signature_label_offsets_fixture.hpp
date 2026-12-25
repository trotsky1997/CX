// SPDX-License-Identifier: Apache-2.0
#pragma once
#include "editor_signature_from_facts.hpp"
#include "editor_call_signature_overloads.hpp"

namespace cx::editor::test {
struct SignatureLabelOffsetsFixture {
    const string uri = "file:///signature-label.cpp", source = "sum(1,2)";
    const Json extent{{"start", offset_position(source,0)}, {"end",offset_position(source,0)}};
    const Json function{{"provider","cxc"},{"typeKindName","function"},{"reportTypeId",7},{"reportUnit","unit"},
        {"elementSpelling","Σ"},{"parameterSpellings",Json::array({"𝕋","𝕋"})},{"variadic",true}};
    Json normalized;

    SignatureLabelOffsetsFixture() {
        const Json raw{{"format","cx-editor-facts/1"},{"provider","cxc"},{"documents",{{uri,{
            {"version",1},{"sourceText",source},{"types",Json::array({{{"range",extent},{"declared",function}}})}
        }}}}};
        normalized=normalize_facts(raw)["documents"][uri];
    }
    Json capabilities(const Json& value) const {
        return {{"textDocument",{{"signatureHelp",{{"signatureInformation",{{"parameterInformation",
            {{"labelOffsetSupport",value}}}}}}}}}};
    }
    Json query(const Json& supported, unsigned active = 1) const {
        return signature_from_facts(normalized,source,0,"sum",active,
            signature_parameter_offsets_supported(capabilities(supported)));
    }
};
}
