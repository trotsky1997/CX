// SPDX-License-Identifier: Apache-2.0
#pragma once
#include "editor_symbol_call_completion.hpp"
#include <stdexcept>
namespace explicit_format_fixture {
using namespace cx;
using namespace cx::editor;
inline void require(bool c,const char* m){if(!c)throw std::runtime_error(m);}
inline Session session(const string& text="item") {
    const string uri="file:///format.cpp";
    Session s; s.snapshot=3;
    s.documents[uri]={{"text",text},{"version",1},{"languageId","cpp"}};
    const Json range={{"start",offset_position(text,0)},{"end",offset_position(text,4)}};
    const Json call={{"parameters",Json::array({{{"name","value"}}})}};
    const Json symbol={{"name","itemPlain"},{"kind",12},{"range",range},
        {"identity",{{"provider","fixture"},{"id","plain"}}},
        {"completion",{{"label","itemPlain"},{"detail","plain detail"},{"call",call},
            {"insertTextFormat",1},{"insertText","itemPlain"}}}};
    const Json workspace={{"name","itemLiteral"},{"identity",{{"provider","fixture"},{"id","literal"}}},
        {"completion",{{"label","itemLiteral"},{"insertTextFormat",1},{"insertText","itemLiteral${literal}"}}}};
    const Json snippet={{"symbolId","snippet"},{"label","itemSnippet"},{"insertTextFormat",2},
        {"insertText","itemSnippet(${1:value})$0"},{"plainText","itemSnippet"}};
    const Json inferred={{"symbolId","inferred"},{"label","itemInferred"},{"call",call}};
    const Json floating={{"symbolId","float"},{"label","itemFloat"},{"insertTextFormat",2.0}};
    const Json unknown={{"symbolId","unknown"},{"label","itemUnknown"},{"insertTextFormat",3}};
    const Json malformed={{"symbolId","bad"},{"label","itemBad"},{"insertTextFormat",2},
        {"insertText","itemBad(${1:value})"},{"plainText",string("bad\0text",8)}};
    const Json raw={{"format","cx-editor-facts/1"},{"provider","fixture"},{"snapshot",3},
        {"documents",{{uri,{{"version",1},{"sourceText",text},{"language","cpp"},
            {"symbols",Json::array({symbol})},{"completions",Json::array({snippet,inferred,floating,unknown,malformed})}}}}},
        {"workspaceCompletions",Json::array({workspace})}};
    s.provider_facts=normalize_facts(raw);
    return s;
}
inline Json project(Session& s, Json support) {
    auto& cap=s.client_capabilities["textDocument"]["completion"]["completionItem"];
    if (!cap.is_object()) cap=Json::object();
    if (support.is_null()) cap.erase("snippetSupport"); else cap["snippetSupport"]=support;
    return provider_symbol_completions(s,{{"textDocument",{{"uri","file:///format.cpp"}}},
        {"position",offset_position("item",2)}},Json::object()).at("items");
}
inline Json by_label(const Json& rows,const string& label){
    for(const auto& row:rows)if(row.at("label")==label)return row;
    return nullptr;
}
inline void check(const Json& rows,bool snippet){
    require(rows.size()==(snippet?5:4),"candidate count or malformed fallback");
    const auto literal=by_label(rows,"itemLiteral"), plain=by_label(rows,"itemPlain");
    require(literal["insertTextFormat"]==1&&literal["textEdit"]["newText"]=="itemLiteral${literal}","literal text reinterpreted");
    require(plain["insertTextFormat"]==1&&plain["textEdit"]["newText"]=="itemPlain","explicit plain transformed");
    const auto supplied=by_label(rows,"itemSnippet"),inferred=by_label(rows,"itemInferred");
    require(supplied["insertTextFormat"]==(snippet?2:1)&&supplied["textEdit"]["newText"]==(snippet?"itemSnippet(${1:value})$0":"itemSnippet"),"supplied snippet projection");
    require(inferred["insertTextFormat"]==(snippet?2:1)&&inferred["textEdit"]["newText"]==(snippet?"itemInferred(${1:value})$0":"itemInferred"),"inferred call untouched");
    require(by_label(rows,"itemFloat").is_null()&&by_label(rows,"itemUnknown").is_null(),"invalid enum accepted");
    require(!by_label(rows,"itemBad").is_null()==snippet,"malformed fallback not isolated");
}
}
