// SPDX-License-Identifier: Apache-2.0
#include "editor_symbol_call_completion.hpp"
#include <stdexcept>
using namespace cx;
using namespace cx::editor;
void require(bool c,const char* m){if(!c)throw std::runtime_error(m);}
int main() {
    const string uri="file:///completion.cpp",text="su";
    Session s; s.snapshot=9;
    s.documents[uri]={{"text",text},{"version",7},{"languageId","cpp"}};
    s.client_capabilities["textDocument"]["completion"]["completionItem"]["resolveSupport"]["properties"]=Json::array({"detail"});
    const Json symbol={{"identity",{{"provider","fixture"},{"id","sum"}}},
        {"name","sum"},{"kind",12},{"uri",uri},{"version",7},
        {"completion",{{"label","sum"},{"detail","reported signature"}}}};
    const Json parent={{"name","scope"},{"uri",uri},{"version",7},{"children",Json::array({symbol})}};
    s.provider_facts={{"provider","fixture"},{"snapshot",9},{"documents",{{uri,
        {{"version",7},{"sourceText",text},{"language","cpp"},{"symbols",Json::array({parent})}}}}}};
    const Json params={{"textDocument",{{"uri",uri}}},{"position",offset_position(text,2)}};
    auto complete=[&](){return provider_symbol_completions(s,params,Json::object()).at("items");};
    auto& root=s.provider_facts["documents"][uri]["symbols"][0];
    auto& row=root["children"][0];
    auto items=complete();
    require(items.size()==1,"current symbol completion missing");
    defer_completion_metadata(s,items);
    const auto item=items[0];
    require(!item.contains("detail") && resolve_completion_item(s,item).at("detail")=="reported signature","current resolve metadata");
    auto unavailable=[&](){
        require(complete().empty(),"noncurrent document symbol offered");
        bool stale=false;
        try{(void)resolve_completion_item(s,item);}catch(const RpcFault& e){stale=e.code==-32801;}
        require(stale,"noncurrent metadata resolved");
    };
    row["version"]=6; unavailable(); row["version"]=7;
    row["version"]=7.0; unavailable(); row["version"]=7;
    row["uri"]="file:///other.cpp"; unavailable(); row["uri"]=uri;
    root["version"]=6; unavailable(); root["version"]=7;
    root["uri"]="file:///other.cpp"; unavailable(); root["uri"]=uri;
    row["uri"]="file://localhost/completion.cpp";
    require(complete().size()==1 && resolve_completion_item(s,item).at("detail")=="reported signature","canonical alias lost");
    root.erase("uri"); root.erase("version"); row.erase("uri"); row.erase("version");
    require(complete().size()==1 && resolve_completion_item(s,item).at("detail")=="reported signature","legacy optional binding lost");
    // Workspace candidate scope is separate: a declaration's own URI can
    // legitimately differ from the target textDocument.
    s.provider_facts["documents"][uri]["symbols"]=Json::array();
    auto candidate=symbol; candidate["uri"]="file:///other.cpp";
    candidate["textDocument"]={{"uri",uri},{"version",7}};
    s.provider_facts["workspaceCompletions"]=Json::array({candidate});
    require(complete().size()==1,"workspace target scope inadvertently changed");
}
