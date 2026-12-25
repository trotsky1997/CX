// SPDX-License-Identifier: Apache-2.0
#pragma once
#include "editor_symbol_call_completion.hpp"
#include <stdexcept>
namespace insert_mode_fixture {
using namespace cx;
using namespace cx::editor;
inline void require(bool c,const char* m){if(!c)throw std::runtime_error(m);}
inline Session session() {
    const string uri="file:///mode.cpp", text="    item";
    Session s; s.snapshot=3;
    s.documents[uri]={{"text",text},{"version",1},{"languageId","cpp"}};
    const Json range={{"start",offset_position(text,4)},{"end",offset_position(text,8)}};
    const Json symbol={{"name","itemBlock"},{"kind",12},{"range",range},
        {"identity",{{"provider","fixture"},{"id","block"}}},
        {"completion",{{"label","itemBlock"},{"detail","block detail"},
            {"insertText","itemBlock({\n    value\n})"},{"insertTextMode",2}}}};
    const Json workspace={{"name","itemLiteral"},{"identity",{{"provider","fixture"},{"id","literal"}}},
        {"completion",{{"label","itemLiteral"},{"insertText","itemLiteral(\n\tvalue\n)"},{"insertTextMode",1}}}};
    const Json direct={{"symbolId","direct"},{"label","itemDirect"},{"insertTextMode",2.0}};
    const Json unknown={{"symbolId","unknown"},{"label","itemUnknown"},{"insertTextMode",3}};
    const Json raw={{"format","cx-editor-facts/1"},{"provider","fixture"},{"snapshot",3},
        {"documents",{{uri,{{"version",1},{"sourceText",text},{"language","cpp"},
            {"symbols",Json::array({symbol})},{"completions",Json::array({direct,unknown})}}}}},
        {"workspaceCompletions",Json::array({workspace})}};
    s.provider_facts=normalize_facts(raw);
    return s;
}
inline Json project(Session& s, Json support) {
    auto& completion=s.client_capabilities["textDocument"]["completion"];
    completion["insertTextMode"]=2; // Client default is not a per-item preference.
    auto& cap=completion["completionItem"];
    if (!cap.is_object()) cap=Json::object();
    if (support.is_null()) cap.erase("insertTextModeSupport"); else cap["insertTextModeSupport"]=support;
    return provider_symbol_completions(s,{{"textDocument",{{"uri","file:///mode.cpp"}}},
        {"position",offset_position("    item",6)}},Json::object()).at("items");
}
inline Json support(Json values){return Json{{"valueSet",values}};}
}
