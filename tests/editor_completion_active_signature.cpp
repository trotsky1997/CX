// SPDX-License-Identifier: Apache-2.0
#include "editor_symbol_call_completion.hpp"
#include <stdexcept>
using namespace cx;
using namespace cx::editor;
void require(bool c,const char* m){if(!c)throw std::runtime_error(m);}
int main(){
    const string uri="file:///completion.cpp",text="su;";
    const Json one={{"label","sum(int x)"},{"parameters",Json::array({{{"name","x"}}})}};
    const Json two={{"label","sum(int x,int y)"},{"parameters",Json::array({{{"name","x"}},{{"name","y"}}})}};
    auto complete=[&](Json signature,Json call=nullptr){
        Session s;s.snapshot=9;
        s.client_capabilities["textDocument"]["completion"]["completionItem"]["snippetSupport"]=true;
        s.documents[uri]={{"text",text},{"version",7},{"languageId","cpp"}};
        s.provider_facts={{"provider","fixture-provider"},{"snapshot",9},{"documents",Json::object()}};
        Json payload={{"label","sum"},{"insertText","sum"}};
        if(!call.is_null())payload["call"]=call;
        const Json row={{"identity",{{"provider","fixture-provider"},{"id","sum-symbol"}}},
            {"name","sum"},{"kind",12},{"completion",payload},{"signature",signature}};
        s.provider_facts["documents"][uri]={{"version",7},{"sourceText",text},{"language","cpp"},{"symbols",Json::array({row})}};
        const auto result=provider_symbol_completions(s,{{"textDocument",{{"uri",uri}}},{"position",offset_position(text,2)}},Json::object());
        require(result.at("items").size()==1,"plain candidate disappeared");
        const auto out=result.at("items")[0];
        const Json expected={{"start",offset_position(text,0)},{"end",offset_position(text,2)}};
        require(out.at("textEdit").at("range")==expected&&out.at("data").at("identity").at("id")=="sum-symbol","edit/identity changed");
        return out;
    };
    const auto expect=[&](Json signature,int format,const char* insertion){
        auto r=complete(std::move(signature));
        require(r.at("insertTextFormat")==format&&r.at("textEdit").at("newText")==insertion,"active signature selection mismatch");
    };
    expect({{"signatures",Json::array({one})}},2,"sum(${1:x})$0");
    expect({{"signatures",Json::array({one})},{"activeSignature",0}},2,"sum(${1:x})$0");
    for(const auto& bad:{Json(1),Json(-1),Json(0.0),Json(nullptr),Json("0"),Json(18446744073709551615ULL)})
        expect({{"signatures",Json::array({one})},{"activeSignature",bad}},1,"sum");
    expect({{"signatures",Json::array({one,two})}},1,"sum");
    expect({{"signatures",Json::array({one,two})},{"activeSignature",1}},2,"sum(${1:x}, ${2:y})$0");
    auto r=complete({{"signatures",Json::array({one})},{"activeSignature",5}},{{"parameters",Json::array({{{"name","explicit"}}})}});
    require(r.at("textEdit").at("newText")=="sum(${1:explicit})$0","separately explicit call contract changed");
}
