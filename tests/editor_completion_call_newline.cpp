// SPDX-License-Identifier: Apache-2.0
#include "editor_symbol_call_completion.hpp"
#include <stdexcept>
using namespace cx;
using namespace cx::editor;
void require(bool c,const char* m){if(!c)throw std::runtime_error(m);}
int main(){
    const string uri="file:///completion.cpp";
    const auto item=[&](const string& text,const char* language,bool snippet=true){
        Session s;
        s.snapshot=9;
        s.client_capabilities["textDocument"]["completion"]["completionItem"]["snippetSupport"]=snippet;
        s.documents[uri]={{"text",text},{"version",7},{"languageId",language}};
        s.provider_facts={{"provider","fixture-provider"},{"snapshot",9},{"documents",Json::object()}};
        s.provider_facts["documents"][uri]={{"version",7},{"sourceText",text},{"language",language}};
        const Json call={{"parameters",Json::array({{{"name","value"}}})}};
        const Json payload={{"label","summation"},{"insertText","summation"},{"call",call}};
        const Json row={{"identity",{{"provider","fixture-provider"},{"id","sum"}}},
            {"name","summation"},{"kind",12},{"textDocument",{{"uri",uri},{"version",7}}},
            {"completion",payload}};
        s.provider_facts["workspaceCompletions"]=Json::array({row});
        const auto r=provider_symbol_completions(s,{{"textDocument",{{"uri",uri}}},{"position",offset_position(text,2)}},Json::object());
        require(r.at("items").size()==1,"explicit completion candidate missing");
        auto out=r.at("items")[0];
        const Json expected={{"start",offset_position(text,0)},{"end",offset_position(text,2)}};
        require(out.at("textEdit").at("range")==expected,"edit is not exact identifier");
        require(out.at("data").at("identity").at("id")=="sum","provider identity changed");
        return out;
    };
    for(const auto* text:{"su (3);","su\n(3);","su\r\n  (3);","su\r\t(3);"}){
        auto r=item(text,"cpp");
        require(r.at("insertTextFormat")==1&&r.at("textEdit").at("newText")=="summation","existing C++ call got duplicate parentheses");
    }
    for(const auto* lang:{"cpp2","c++","c"}){
        auto r=item("su\n(3);",lang);
        require(r.at("insertTextFormat")==1&&r.at("textEdit").at("newText")=="summation","C-family newline existing call");
    }
    auto r=item("su\n;","cpp");
    require(r.at("insertTextFormat")==2&&r.at("textEdit").at("newText")=="summation(${1:value})$0","absent call no snippet");
    r=item("su\n(3)","python");
    require(r.at("insertTextFormat")==2,"non-C newline handling changed");
    r=item("su\n(3);","cpp",false);
    require(r.at("insertTextFormat")==1&&r.at("textEdit").at("newText")=="summation","plain client changed");
    for (const auto* text : {"su/*note*/(3);", "su /* (fake) */ /* more */ \n (3);", "su/* first\r\nsecond */(3);"}) {
        r=item(text,"cpp");
        require(r.at("insertTextFormat")==1&&r.at("textEdit").at("newText")=="summation","existing call across block comment duplicated");
    }
    r=item("su/* (fake) */;","cpp");
    require(r.at("insertTextFormat")==2,"comment punctuation mistaken for real call");
    r=item("su/* unclosed (3);","cpp");
    require(r.at("insertTextFormat")==2,"incomplete comment mistaken for real call");
    r=item("su/* note */(3);","python");
    require(r.at("insertTextFormat")==2,"non-C comment handling changed");
    for (const string newline : {"\n","\r\n","\r"}) {
        r=item("su// (fake)"+newline+"  (3);","cpp");
        require(r.at("insertTextFormat")==1,"existing call after line comment duplicated");
        r=item("su//"+string(1,'\\')+newline+"(fake)"+newline+"/*another*/ (3);","cpp");
        require(r.at("insertTextFormat")==1,"real call after continued comment lost");
        r=item("su//"+string(1,'\\')+newline+"(fake)"+newline+";","cpp");
        require(r.at("insertTextFormat")==2,"spliced comment punctuation mistaken for real call");
    }
    r=item("su// fake (3);","cpp");
    require(r.at("insertTextFormat")==2,"unterminated line comment mistaken for call");
    r=item("su// note\n(3);","python");
    require(r.at("insertTextFormat")==2,"non-C line comment handling changed");
}
