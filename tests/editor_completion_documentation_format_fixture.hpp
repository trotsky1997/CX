// SPDX-License-Identifier: Apache-2.0
#pragma once
#include "editor_symbol_call_completion.hpp"
#include <stdexcept>
namespace completion_docs_fixture {
using namespace cx;
using namespace cx::editor;
inline void require(bool c,const char* m){if(!c)throw std::runtime_error(m);}
inline const Json plain={{"kind","plaintext"},{"value","plain <T>\nnext"}};
inline const Json markdown={{"kind","markdown"},{"value","**typed** `T`"}};
inline Session session() {
    const string uri="file:///docs.cpp",text="item";
    Session s; s.snapshot=3;
    s.documents[uri]={{"text",text},{"version",1},{"languageId","cpp"}};
    const Json range={{"start",offset_position(text,0)},{"end",offset_position(text,4)}};
    const Json symbol={{"name","itemBlock"},{"kind",12},{"range",range},
        {"identity",{{"provider","fixture"},{"id","block"}}},
        {"completion",{{"label","itemBlock"},{"detail","block detail"},{"documentation",markdown}}}};
    const Json workspace={{"name","itemLiteral"},{"identity",{{"provider","fixture"},{"id","literal"}}},
        {"completion",{{"label","itemLiteral"},{"documentation",plain}}}};
    const Json direct={{"symbolId","direct"},{"label","itemDirect"},{"documentation","legacy string"}};
    const Json bad={{"symbolId","bad"},{"label","itemBad"},{"documentation",{{"kind","markdown"},{"value",true}}}};
    const Json unknown={{"symbolId","unknown"},{"label","itemUnknown"},{"documentation",{{"kind","html"},{"value","text"}}}};
    const Json raw={{"format","cx-editor-facts/1"},{"provider","fixture"},{"snapshot",3},
        {"documents",{{uri,{{"version",1},{"sourceText",text},{"language","cpp"},
            {"symbols",Json::array({symbol})},{"completions",Json::array({direct,bad,unknown})}}}}},
        {"workspaceCompletions",Json::array({workspace})}};
    s.provider_facts=normalize_facts(raw);
    return s;
}
inline Json project(Session& s, Json formats) {
    auto& cap=s.client_capabilities["textDocument"]["completion"]["completionItem"];
    if (!cap.is_object()) cap=Json::object();
    if (formats.is_null()) cap.erase("documentationFormat"); else cap["documentationFormat"]=formats;
    return provider_symbol_completions(s,{{"textDocument",{{"uri","file:///docs.cpp"}}},
        {"position",offset_position("item",2)}},Json::object()).at("items");
}
inline Json doc_values(const Json& rows){
    Json docs=Json::array(); for(const auto& row:rows)docs.push_back(row.value("documentation",Json(nullptr)));
    return docs;
}
}
