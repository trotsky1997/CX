// SPDX-License-Identifier: Apache-2.0
#include "editor_symbol_call_completion.hpp"
#include <stdexcept>
using namespace cx;
using namespace cx::editor;
void require(bool c,const char* m){if(!c)throw std::runtime_error(m);}
int main() {
    const string uri="file:///kind.cpp", text="item";
    Session s; s.snapshot=3;
    s.documents[uri]={{"text",text},{"version",1},{"languageId","cpp"}};
    s.provider_facts={{"provider","fixture"},{"snapshot",3},{"documents",Json::object()}};
    auto& facts=s.provider_facts["documents"][uri];
    facts={{"version",1},{"sourceText",text},{"language","cpp"},{"symbols",Json::array()}};
    const std::pair<int,int> kinds[]={{1,17},{2,9},{3,9},{4,9},{5,7},{6,2},{7,10},{8,5},
        {9,4},{10,13},{11,8},{12,3},{13,6},{14,21},{15,1},{22,20},{23,22},{24,23},{25,24},{26,25}};
    for (const auto [symbol,completion]:kinds) {
        const string name="item"+std::to_string(symbol);
        facts["symbols"].push_back({{"identity",{{"provider","fixture"},{"id",name}}},
            {"name",name},{"kind",symbol},{"completion",{{"label",name}}}});
    }
    facts["symbols"].push_back({{"identity",{{"provider","fixture"},{"id","override"}}},
        {"name","itemOverride"},{"kind",7},{"completion",{{"label","itemOverride"},{"kind",3}}}});
    const auto r=provider_symbol_completions(s,{{"textDocument",{{"uri",uri}}},{"position",offset_position(text,4)}},Json::object());
    require(r.at("items").size()==std::size(kinds)+1,"missing explicit symbol rows");
    for (std::size_t i=0;i<std::size(kinds);++i) {
        const auto& item=r.at("items")[i];
        require(item.at("kind")==kinds[i].second,"incorrect projected completion kind");
        require(item.at("label")=="item"+std::to_string(kinds[i].first),"symbol identity/order changed");
    }
    require(r.at("items").back().at("kind")==3,"explicit completion payload kind overwritten");

    // Use ordinary report ingestion for both document symbols and workspace
    // completions, including opaque provider-specific display metadata.
    const auto range=Json{{"start",offset_position(text,0)},{"end",offset_position(text,4)}};
    Json detailed={{"label","itemCall"},{"detail","compiler observation"},
        {"labelDetails",{{"detail","(int)"},{"description","ns::Widget"}}}};
    Json doc_symbol={{"name","itemCall"},{"range",range},{"identity",{{"provider","fixture"},{"id","call"}}},
        {"kind",12},{"completion",detailed}};
    Json workspace={{"identity",{{"provider","fixture"},{"id","other"}}},
        {"name","itemOther"},{"completion",{{"label","itemOther"},{"labelDetails",{{"description","namespace"},{"detail",false}}}}}};
    auto alternate=doc_symbol;
    alternate["completion"]["labelDetails"]["detail"]="(long)";
    const Json raw={{"format","cx-editor-facts/1"},{"provider","fixture"},{"snapshot",3},
        {"documents",{{uri,{{"version",1},{"sourceText",text},{"language","cpp"},
            {"symbols",Json::array({doc_symbol,doc_symbol,alternate})}}}}},
        {"workspaceCompletions",Json::array({workspace})}};
    s.provider_facts=normalize_facts(raw);
    const Json params={{"textDocument",{{"uri",uri}}},{"position",offset_position(text,4)}};
    auto project=[&](){return provider_symbol_completions(s,params,Json::object())["items"];};
    auto legacy=project();
    require(legacy.size()==2&&!legacy[0].contains("labelDetails")&&!legacy[1].contains("labelDetails"),"unsupported labelDetails shown");
    auto& capability=s.client_capabilities["textDocument"]["completion"]["completionItem"];
    capability["labelDetailsSupport"]=true;
    auto rich=project();
    require(rich.size()==3,"distinct presentation details conflated");
    require(rich[0]["labelDetails"]==Json({{"description","namespace"}}),"invalid field retained or explicit description lost");
    require(rich[1]["labelDetails"]==detailed["labelDetails"]&&rich[2]["labelDetails"]["detail"]=="(long)","normalized label details lost");
    require(rich[1]["label"]==legacy[1]["label"]&&rich[1]["textEdit"]==legacy[1]["textEdit"],"label details changed insertion");
    capability["resolveSupport"]={{"properties",Json::array({"detail"})}};
    auto deferred=project();
    defer_completion_metadata(s,deferred);
    require(!deferred[1].contains("detail")&&deferred[1]["labelDetails"]==rich[1]["labelDetails"],"label details unexpectedly deferred");
    auto resolved=resolve_completion_item(s,deferred[1]);
    require(resolved["detail"]=="compiler observation"&&resolved["labelDetails"]==rich[1]["labelDetails"],"label details lost on resolve");
    capability["labelDetailsSupport"]="true";
    require(!project()[1].contains("labelDetails"),"nonboolean labelDetails capability accepted");

    auto middle=params;
    middle["position"]=offset_position(text,2);
    const auto get_middle=[&](){return provider_symbol_completions(s,middle,Json::object())["items"];};
    auto legacy_middle=get_middle();
    require(legacy_middle[1]["textEdit"]["range"]==range,"legacy replacement range changed");
    capability["insertReplaceSupport"]=true;
    auto dual=get_middle();
    const Json insert={{"start",offset_position(text,0)},{"end",offset_position(text,2)}};
    require(dual.size()==legacy_middle.size(),"insert/replace capability changed candidate count");
    require(dual[1]["textEdit"]==Json({{"newText",legacy_middle[1]["textEdit"]["newText"]},{"insert",insert},{"replace",range}}),
        "exact insert and replace ranges not emitted");
    defer_completion_metadata(s,dual);
    auto dual_resolved=resolve_completion_item(s,dual[1]);
    require(dual_resolved["textEdit"]==dual[1]["textEdit"],"resolve changed insert/replace ranges");
    capability["insertReplaceSupport"]="true";
    require(get_middle()[1]["textEdit"]==legacy_middle[1]["textEdit"],"nonboolean capability changed edit shape");

    auto calls=raw;
    auto& call=calls["documents"][uri]["symbols"][0]["completion"];
    call["call"]={{"parameters",Json::array({{{"name","value"}}})}};
    calls["documents"][uri]["symbols"].erase(calls["documents"][uri]["symbols"].begin()+1,calls["documents"][uri]["symbols"].end());
    s.provider_facts=normalize_facts(calls);
    capability["snippetSupport"]=true;
    capability["insertReplaceSupport"]=true;
    const auto snippet=get_middle()[1];
    require(snippet["insertTextFormat"]==2&&snippet["textEdit"]["newText"]=="itemCall(${1:value})$0","snippet lost under dual edit");
    require(snippet["textEdit"]["insert"]==insert&&snippet["textEdit"]["replace"]==range,"snippet range changed");

    calls["documents"][uri]["symbols"][0]["deprecated"]=true;
    calls["workspaceCompletions"][0]["deprecated"]=true;
    s.provider_facts=normalize_facts(calls);
    capability.erase("tagSupport");capability.erase("deprecatedSupport");
    auto unmarked=get_middle();
    require(!unmarked[1].contains("tags")&&!unmarked[1].contains("deprecated"),"unrequested deprecation metadata added");
    capability["tagSupport"]={{"valueSet",Json::array({1})}};
    auto marked=get_middle();
    require(marked[0]["tags"]==Json::array({1})&&marked[1]["tags"]==Json::array({1}),"normalized workspace/document deprecation lost");
    require(marked[1]["textEdit"]==unmarked[1]["textEdit"],"deprecation changed insertion");
    defer_completion_metadata(s,marked);
    require(resolve_completion_item(s,marked[1])["tags"]==Json::array({1}),"deprecation lost on resolve");
    capability["tagSupport"]["valueSet"]=Json::array({1.0});
    capability["deprecatedSupport"]=true;
    auto legacy_deprecated=get_middle();
    require(!legacy_deprecated[1].contains("tags")&&legacy_deprecated[1]["deprecated"]==true,"legacy deprecation capability not used");
    calls["documents"][uri]["symbols"][0]["deprecated"]=false;
    calls["workspaceCompletions"][0]["deprecated"]="true";
    s.provider_facts=normalize_facts(calls);
    capability["tagSupport"]["valueSet"]=Json::array({1});
    auto not_deprecated=get_middle();
    require(!not_deprecated[0].contains("tags")&&!not_deprecated[1].contains("tags")&&!not_deprecated[1].contains("deprecated"),"false/nonboolean deprecation inferred");
    calls["documents"][uri]["symbols"][0]["deprecated"]=true;
    calls["documents"][uri]["symbols"][0]["completion"]["tags"]=Json::array({1});
    s.provider_facts=normalize_facts(calls);
    require(get_middle()[1]["tags"]==Json::array({1}),"explicit deprecated tag duplicated");
}
