// SPDX-License-Identifier: Apache-2.0
#pragma once
#include "editor_symbol_call_completion.hpp"
#include <stdexcept>
namespace commit_fixture {
using namespace cx;
using namespace cx::editor;
inline void require(bool c,const char* m){if(!c)throw std::runtime_error(m);}
inline Session session() {
    const string uri="file:///commit.cpp", text="item";
    Session s; s.snapshot=3;
    s.documents[uri]={{"text",text},{"version",1},{"languageId","cpp"}};
    const Json range={{"start",offset_position(text,0)},{"end",offset_position(text,4)}};
    const Json symbol={{"name","itemMember"},{"kind",12},{"range",range},
        {"identity",{{"provider","fixture"},{"id","member"}}},
        {"completion",{{"label","itemMember"},{"detail","typed member"},
            {"commitCharacters",Json::array({".","(", ";","é","::","𝕋","",false,"."})}}}};
    const Json workspace={{"name","itemWorkspace"},{"identity",{{"provider","fixture"},{"id","workspace"}}},
        {"completion",{{"label","itemWorkspace"},{"commitCharacters",Json::array()}}}};
    const Json direct={{"symbolId","direct"},{"label","itemDirect"},{"commitCharacters","."}};
    const Json raw={{"format","cx-editor-facts/1"},{"provider","fixture"},{"snapshot",3},
        {"documents",{{uri,{{"version",1},{"sourceText",text},{"language","cpp"},
            {"symbols",Json::array({symbol})},{"completions",Json::array({direct})}}}}},
        {"workspaceCompletions",Json::array({workspace})}};
    s.provider_facts=normalize_facts(raw);
    return s;
}
inline Json project(Session& s, Json support) {
    auto& cap=s.client_capabilities["textDocument"]["completion"]["completionItem"];
    if (!cap.is_object()) cap=Json::object();
    if (support.is_null()) cap.erase("commitCharactersSupport"); else cap["commitCharactersSupport"]=support;
    return provider_symbol_completions(s,{{"textDocument",{{"uri","file:///commit.cpp"}}},
        {"position",offset_position("item",4)}},Json::object()).at("items");
}
}
