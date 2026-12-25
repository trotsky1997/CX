// SPDX-License-Identifier: Apache-2.0
#pragma once
#include "editor_symbol_call_completion.hpp"
#include <stdexcept>
namespace preselect_fixture {
using namespace cx;
using namespace cx::editor;
inline void require(bool c,const char* m){if(!c)throw std::runtime_error(m);}
inline Session session() {
    const string uri="file:///select.cpp", text="item";
    Session s; s.snapshot=3;
    s.documents[uri]={{"text",text},{"version",1},{"languageId","cpp"}};
    const Json range={{"start",offset_position(text,0)},{"end",offset_position(text,4)}};
    const Json symbol={{"name","itemBlock"},{"kind",12},{"range",range},
        {"identity",{{"provider","fixture"},{"id","block"}}},
        {"completion",{{"label","itemBlock"},{"detail","block detail"},{"preselect",false},{"sortText","20"}}}};
    const Json workspace={{"name","itemLiteral"},{"identity",{{"provider","fixture"},{"id","literal"}}},
        {"completion",{{"label","itemLiteral"},{"preselect",true},{"sortText","30"}}}};
    const Json direct={{"symbolId","direct"},{"label","itemDirect"},{"preselect",1},{"sortText","10"}};
    const Json other={{"symbolId","other"},{"label","itemOther"},{"preselect",true}};
    const Json absent={{"symbolId","absent"},{"label","itemAbsent"}};
    const Json raw={{"format","cx-editor-facts/1"},{"provider","fixture"},{"snapshot",3},
        {"documents",{{uri,{{"version",1},{"sourceText",text},{"language","cpp"},
            {"symbols",Json::array({symbol})},{"completions",Json::array({direct,other,absent})}}}}},
        {"workspaceCompletions",Json::array({workspace})}};
    s.provider_facts=normalize_facts(raw);
    return s;
}
inline Json project(Session& s, Json support) {
    auto& cap=s.client_capabilities["textDocument"]["completion"]["completionItem"];
    if (!cap.is_object()) cap=Json::object();
    if (support.is_null()) cap.erase("preselectSupport"); else cap["preselectSupport"]=support;
    return provider_symbol_completions(s,{{"textDocument",{{"uri","file:///select.cpp"}}},
        {"position",offset_position("item",2)}},Json::object()).at("items");
}
}
