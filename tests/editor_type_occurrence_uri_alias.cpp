// SPDX-License-Identifier: Apache-2.0
#include "editor_type_occurrences.hpp"
#include <stdexcept>
using namespace cx;
using namespace cx::editor;
void require(bool c,const char* m){if(!c)throw std::runtime_error(m);}
int main(){
    const string uri="file:///source.cpp",alias="file://localhost/source.cpp",other="file:///other.cpp";
    const string text="int x;";
    const Json range={{"start",{{"line",0},{"character",0}}},{"end",{{"line",0},{"character",3}}}};
    auto native=[](const char* unit){
        return Json{{"kind","cx.native-type/1"},{"provider","cxc"},{"origin","cxc.editor-facts.v1"},
                    {"reportUnit",unit},{"reportTypeId",1},{"spelling","int"}};
    };
    Session s;s.snapshot=9;
    s.documents[uri]={{"text",text},{"version",7}};
    s.documents[other]={{"text",text},{"version",7}};
    s.facts["documents"][alias]={{"sourceText",text},{"version",7},{"types",Json::array({
        {{"range",range},{"computed",native("unit")},{"declared",native("unit")}},
        {{"range",range},{"computed",native("foreign-unit")}}
    })}};
    s.facts["documents"][other]={{"sourceText",text},{"version",7},{"types",Json::array({
        {{"range",range},{"computed",native("unit")}}
    })}};
    const auto query=[&](const string& filter){
        Json params={{"snapshot",9},{"reportUnit","unit"},{"reportTypeId",1},{"role","computed"}};
        if(!filter.empty())params["uri"]=filter;
        return native_type_occurrences(s,params);
    };
    const auto exact=Json::array({{{"uri",uri},{"range",range},{"role","computed"},{"spelling","int"}}});
    for(const auto& spelling:{uri,alias}){
        auto r=query(spelling);
        require(r.at("occurrences")==exact&&r.at("total")==1,"equivalent local URI lost type occurrence");
    }
    auto r=query("");
    require(r.at("total")==2,"distinct documents/units not separated");
    r=query(other);
    require(r.at("total")==1&&r.at("occurrences")[0].at("uri")==other,"other document filter");
    s.documents[uri]["version"]=8;
    require(query(alias).at("occurrences").empty(),"stale aliased document navigated");
    s.documents[uri]["version"]=7;
    s.documents[uri]["text"]="different";
    require(query(uri).at("occurrences").empty(),"mismatched source text navigated");

    s.documents[uri]["text"]=text;
    Json call_type=native("unit");
    Json call={{"reportUnit","unit"},{"arityKnown",true},{"variadic",false},{"returnType",call_type},
        {"parameters",Json::array({{{"position",2},{"type",call_type}},{{"position",5},{"type",call_type}},
            {{"position",-1},{"type",call_type}},{{"position",3},{"type",native("foreign-unit")}}})}};
    auto float_type=call_type;float_type["reportTypeId"]=1.0;
    call["parameters"].push_back({{"position",4},{"type",float_type}});
    Json row={{"range",range},{"uri",alias},{"version",7},{"computed",call_type},{"cx",{{"callContext",call}}}};
    Json stale=row;stale["version"]=6;
    Json foreign=row;foreign["cx"]["callContext"]["reportUnit"]="foreign-unit";
    foreign.erase("computed");
    const Json raw={{"format","cx-editor-facts/1"},{"provider","cxc"},{"snapshot",9},
        {"documents",{{uri,{{"sourceText",text},{"version",7},{"language","cpp"},
            {"types",Json::array({row,stale,foreign})}}}}}};
    s.facts=normalize_facts(raw);
    Json params={{"snapshot",9},{"reportUnit","unit"},{"reportTypeId",1},{"uri",alias}};
    auto ordinary=native_type_occurrences(s,params);
    require(ordinary["occurrences"]==exact&&ordinary["total"]==1,"default occurrence roles changed");
    params["roles"]=Json::array({"callContext.returnType","callContext.parameters.type"});
    auto related=native_type_occurrences(s,params);
    const Json expected=Json::array({
        {{"uri",uri},{"range",range},{"role","callContext.returnType"},{"spelling","int"}},
        {{"uri",uri},{"range",range},{"role","callContext.parameters.type"},{"spelling","int"},{"parameterPosition",2}},
        {{"uri",uri},{"range",range},{"role","callContext.parameters.type"},{"spelling","int"},{"parameterPosition",5}}});
    require(related["occurrences"]==expected&&related["total"]==3,"explicit call context type occurrences lost or inferred");
    params["limit"]=2;
    related=native_type_occurrences(s,params);
    require(related["total"]==3&&related["returned"]==2&&related["truncated"]==true,"call context limit changed");
    params["reportUnit"]="foreign-unit";
    related=native_type_occurrences(s,params);
    require(related["total"]==1&&related["occurrences"][0]["parameterPosition"]==3,"cross-unit call context identity leaked");
}
