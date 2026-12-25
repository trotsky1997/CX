// SPDX-License-Identifier: Apache-2.0
#include "editor_type_hierarchy.hpp"
#include <stdexcept>
using namespace cx;
using namespace cx::editor;
void require(bool c,const char* m){if(!c)throw std::runtime_error(m);}
Json pos(int c){return {{"line",0},{"character",c}};}
Json range(int a,int b){return {{"start",pos(a)},{"end",pos(b)}};}
int main(){
    const string uri="file:///types.cpp",text="Base Child Other";
    const Json base={{"identity","base"},{"name","Base"},{"kind",5},{"range",range(0,4)}};
    const Json child={{"identity","child"},{"name","Child"},{"kind",5},{"range",range(5,10)},
                      {"supertypes",Json::array({"base"})}};
    Session s;s.snapshot=9;
    s.documents[uri]={{"version",1},{"text",text}};
    s.provider_facts={{"snapshot",9},{"documents",{{uri,{{"version",1},{"sourceText",text},
        {"types",Json::array({base,base,child,child})}}}}}};
    const auto prepared=lsp_type_hierarchy(s,"textDocument/prepareTypeHierarchy",
        {{"textDocument",{{"uri",uri},{"version",1}}},{"position",pos(6)}});
    require(prepared.size()==1&&prepared[0].at("name")=="Child","exact duplicate prepare changed");
    const Json request={{"item",prepared[0]}};
    auto parents=lsp_type_hierarchy(s,"typeHierarchy/supertypes",request);
    require(parents.size()==1&&parents[0].at("name")=="Base"&&parents[0].at("range")==range(0,4),"exact duplicate child cannot resolve");
    auto children=lsp_type_hierarchy(s,"typeHierarchy/subtypes",{{"item",parents[0]}});
    require(children.size()==1&&children[0].at("name")=="Child"&&children[0].at("range")==range(5,10),"exact duplicate base cannot resolve");
    auto& types=s.provider_facts["documents"][uri]["types"];
    types[3]["supertypes"]=Json::array({"other"});
    require(lsp_type_hierarchy(s,"typeHierarchy/supertypes",request).empty(),"conflicting provider record resolved");
    types[3]=child;
    types[3]["range"]=range(11,16);
    require(lsp_type_hierarchy(s,"typeHierarchy/supertypes",request).empty(),"conflicting location resolved");
    // Some ordinary type observations have an identity but no display name.
    // They are not selectable hierarchy items: related() already ignores them.
    auto nameless=child; nameless["identity"]="nameless"; nameless.erase("name");
    auto empty=child; empty["identity"]="empty"; empty["name"]="";
    auto malformed=child; malformed["identity"]="malformed"; malformed["name"]=13;
    types=Json::array({base,nameless,empty,malformed,child});
    const auto named=lsp_type_hierarchy(s,"textDocument/prepareTypeHierarchy",
        {{"textDocument",{{"uri",uri},{"version",1}}},{"position",pos(6)}});
    require(named.size()==1 && named[0].at("name")=="Child","non-displayable type offered in prepare");
    parents=lsp_type_hierarchy(s,"typeHierarchy/supertypes",{{"item",named[0]}});
    require(parents.size()==1 && parents[0].at("name")=="Base","named row lost its relation");
    children=lsp_type_hierarchy(s,"typeHierarchy/subtypes",{{"item",parents[0]}});
    require(children.size()==1 && children[0].at("name")=="Child","non-displayable subtype leaked");
    types=Json::array({base,nameless,empty,malformed});
    require(lsp_type_hierarchy(s,"textDocument/prepareTypeHierarchy",
        {{"textDocument",{{"uri",uri},{"version",1}}},{"position",pos(6)}}).empty(),"unnamed items still offered");
    // Native point-only records preserve their reported location rather
    // than guessing a name extent. Exact position alone can select it.
    auto point=child;
    point["range"]=range(5,5);
    types=Json::array({base,point});
    auto at=[&](int c) {
        return lsp_type_hierarchy(s,"textDocument/prepareTypeHierarchy",
            {{"textDocument",{{"uri",uri},{"version",1}}},{"position",pos(c)}});
    };
    const auto exact=at(5);
    require(exact.size()==1 && exact[0].at("range")==range(5,5) &&
        exact[0].at("selectionRange")==range(5,5),"exact point type not offered");
    require(at(4).empty() && at(6).empty(),"point expanded beyond reported location");
    parents=lsp_type_hierarchy(s,"typeHierarchy/supertypes",{{"item",exact[0]}});
    require(parents.size()==1 && parents[0].at("name")=="Base","point type explicit base lost");
    children=lsp_type_hierarchy(s,"typeHierarchy/subtypes",{{"item",parents[0]}});
    require(children.size()==1 && children[0].at("selectionRange")==range(5,5),"point subtype changed range");
    types=Json::array({base,child});
    require(at(5).size()==1 && at(10).empty(),"ordinary half-open extent changed");
    types[0]["deprecated"]=true;
    types[1]["deprecated"]=true;
    auto marked=at(5);
    require(marked.size()==1&&marked[0].at("tags")==Json::array({1}),"prepared deprecated type tag missing");
    parents=lsp_type_hierarchy(s,"typeHierarchy/supertypes",{{"item",marked[0]}});
    require(parents.size()==1&&parents[0].at("tags")==Json::array({1}),"parent deprecated type tag missing");
    children=lsp_type_hierarchy(s,"typeHierarchy/subtypes",{{"item",parents[0]}});
    require(children.size()==1&&children[0].at("tags")==Json::array({1}),"child deprecated type tag missing");
    types[1]["deprecated"]="true";
    require(!at(5)[0].contains("tags"),"string deprecated status treated as true");
    types[1]["deprecated"]=false;
    require(!at(5)[0].contains("tags"),"false deprecated status treated as true");
    types=Json::array({base,child});
    types[1]["uri"]="file://localhost/types.cpp";
    types[1]["version"]=1;
    auto current=at(5);
    require(current.size()==1,"canonical row binding omitted");
    types[0]["version"]=2;
    require(lsp_type_hierarchy(s,"typeHierarchy/supertypes",{{"item",current[0]}}).empty(),"stale parent shown");
    types[0]["version"]=1;
    parents=lsp_type_hierarchy(s,"typeHierarchy/supertypes",{{"item",current[0]}});
    require(parents.size()==1,"current parent lost");
    types[1]["uri"]="file:///other.cpp";
    require(at(5).empty(),"unrelated row URI offered");
    require(lsp_type_hierarchy(s,"typeHierarchy/subtypes",{{"item",parents[0]}}).empty(),"unrelated subtype returned");
    types[1]["uri"]=uri;
    types[1]["version"]=1.0;
    require(at(5).empty(),"floating row generation treated as integer");
    require(lsp_type_hierarchy(s,"typeHierarchy/supertypes",{{"item",current[0]}}).empty(),"floating selected type resolved");
    types[1].erase("version");types[1].erase("uri");
    require(at(5).size()==1,"legacy row binding omitted");

    // Exercise real report ingestion, not just the already-normalized fixture.
    auto raw=s.provider_facts;
    raw["format"]="cx-editor-facts/1"; raw["provider"]="fixture";
    auto& raw_types=raw["documents"][uri]["types"];
    raw_types[0]["deprecated"]=true;
    raw_types[1]["uri"]="file://localhost/types.cpp";
    raw_types[1]["version"]=1;
    s.provider_facts=normalize_facts(raw);
    const auto normalized=at(5);
    require(normalized.size()==1,"normalized current type not prepared");
    parents=lsp_type_hierarchy(s,"typeHierarchy/supertypes",{{"item",normalized[0]}});
    require(parents.size()==1&&parents[0].at("tags")==Json::array({1}),"normalized deprecated status lost");
    raw_types[0]["version"]=2;
    s.provider_facts=normalize_facts(raw);
    require(lsp_type_hierarchy(s,"typeHierarchy/supertypes",{{"item",normalized[0]}}).empty(),"normalized stale parent reused");
    raw_types[1]["uri"]="file:///other.cpp";
    s.provider_facts=normalize_facts(raw);
    require(at(5).empty(),"normalized unrelated source binding lost");

    raw_types[0]["version"]=1;
    raw_types[1]["uri"]=uri;
    raw_types[1]["range"]=range(5,12);
    raw_types[1]["selectionRange"]=range(5,10);
    raw_types[0]["selectionRange"]=range(1,3);
    s.provider_facts=normalize_facts(raw);
    auto selected=at(5);
    require(selected.size()==1&&selected[0]["range"]==range(5,12)&&selected[0]["selectionRange"]==range(5,10),
        "normalized explicit name selection lost");
    parents=lsp_type_hierarchy(s,"typeHierarchy/supertypes",{{"item",selected[0]}});
    require(parents.size()==1&&parents[0]["selectionRange"]==range(1,3),"parent selection lost");
    children=lsp_type_hierarchy(s,"typeHierarchy/subtypes",{{"item",parents[0]}});
    require(children.size()==1&&children[0]["selectionRange"]==range(5,10),"child selection lost");
    raw_types[1]["selectionRange"]=range(4,10);
    s.provider_facts=normalize_facts(raw);
    require(at(5).empty(),"selection outside extent fabricated");
    raw_types[1]["selectionRange"]=range(6,6);
    s.provider_facts=normalize_facts(raw);
    require(at(5)[0]["selectionRange"]==range(6,6),"explicit point selection expanded");
    raw_types[1].erase("selectionRange");
    s.provider_facts=normalize_facts(raw);
    require(at(5)[0]["selectionRange"]==range(5,12),"omitted selection fallback changed");
    raw_types[1]["selectionRange"]=range(5,10);
    s.provider_facts=normalize_facts(raw);
    const string original="file:///types.cpp2";
    s.facts["sourceMaps"]=Json::array({{{"generatedUri",uri},{"generatedRange",range(5,12)},
        {"originalUri",original},{"originalRange",range(0,7)}}});
    auto mapped=at(5);
    require(mapped.size()==1&&mapped[0]["uri"]==original&&mapped[0]["range"]==range(0,7)&&
        mapped[0]["selectionRange"]==range(0,5),"selection mapping lost exact contained coordinates");
    s.facts["sourceMaps"].push_back({{"generatedUri",uri},{"generatedRange",range(5,10)},
        {"originalUri","file:///elsewhere.cpp2"},{"originalRange",range(0,5)}});
    require(at(5).empty(),"ambiguous selection mapping emitted");
}
