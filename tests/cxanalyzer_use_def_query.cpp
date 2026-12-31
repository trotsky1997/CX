// SPDX-License-Identifier: Apache-2.0
#include <cx/analyzer/memory_region_query.hpp>
#include <cx/json_profile.hpp>
#include <fstream>
#include <stdexcept>
using J=nlohmann::json;
using cx::analyzer::memory_region_query;
void require(bool c,const char* m){if(!c)throw std::runtime_error(m);}
int main(int argc,char**argv){
    require(argc==2,"facts path");std::ifstream s(argv[1]);J report;s>>report;
    const auto query=[&](const char* name,J filter){
        filter["function"]=name;auto q=memory_region_query(report,filter);
        require(q.at("functions").size()==1&&q.at("provesNoAlias")==false,"function/proof");return q;
    };
    const char* key="useDef"; const J* f=nullptr;
    for(const auto& x:report.at("functions"))if(x.at("name")=="clean_locals")f=&x;
    require(f,"actual function missing");
    const auto& stage=f->at(key); const auto& rows=stage.at("uses");
    require(stage.at("status")=="computed"&&stage.at("completed")==true,"actual computed stage");
    J metadata=J::object();
    for(const auto* k:{"status","completed","requested","device","attempted","fallback","instructionIds","parameterIds"})
        if(stage.contains(k))metadata[k]=stage.at(k);
    auto q=query("clean_locals",J::object());
    require(q.at("functions")[0].at(key)==rows,"actual uses missing");
    require(q.at("coverage")[0].at(key)=="computed"&&q.at("coverage")[0].at("useDefDetails")==metadata,"coverage metadata lost");
    bool parameter=false,instruction=false;
    for(const auto& row:rows){
        const auto inst=row.at("instruction");
        J expected=J::array();
        for(const auto& r:rows)if(r.at("instruction")==inst)expected.push_back(r);
        q=query("clean_locals",{{"instruction",inst}});
        require(q.at("functions")[0].at(key)==expected,"use instruction exact selection");
        require(q.at("coverage")[0].at("useDefDetails")==metadata,"filtered scope lost");
        if(row.at("definitionKind")=="parameter"){
            parameter=true; require(row.at("definition").is_null(),"parameter fixture definition should be null");
            for(const auto& r:query("clean_locals",{{"instruction",inst},{"definition",0}}).at("functions")[0].at(key))
                require(r.at("definitionKind")=="instruction"&&r.at("definition")==0,"parameter treated as definition 0");
        }
        if(row.at("definitionKind")=="instruction"){
            instruction=true;
            const auto def=row.at("definition"); expected=J::array();
            for(const auto& r:rows)if(r.at("instruction")==inst&&r.at("definitionKind")=="instruction"&&r.at("definition")==def) expected.push_back(r);
            require(query("clean_locals",{{"instruction",inst},{"definition",def}}).at("functions")[0].at(key)==expected,"explicit instruction definition");
        }
    }
    require(parameter&&instruction,"actual parameter/definition evidence absent");
    require(query("clean_locals",{{"temporary",0}}).at("functions")[0].at(key).empty(),"value inferred as temp");
    // Independent projection controls not producer output.
    const J cases=J::array({
        {{"value",0},{"instruction",0},{"definition",0},{"definitionKind","instruction"}},
        {{"value",0},{"instruction",0},{"definition",0},{"definitionKind","parameter"}},
        {{"instruction",0},{"definition",0},{"definitionKind","unresolved"}},
        {{"instruction",0},{"definition",0.0},{"definitionKind","instruction"}},
        {{"instruction",0},{"definition",nullptr},{"definitionKind","instruction"}},
        {{"instruction",0},{"definition",4294967295u},{"definitionKind","instruction"}}
    });
    report={{"factsSchema","cxc.lowir-facts.v1"},{"functions",J::array({
        {{"name","valid"},{"symbol",0},{key,{{"status","computed"},{"completed",true},{"uses",cases}}}},
        {{"name","empty"},{"symbol",1},{key,{{"status","computed"},{"completed",true},{"uses",J::array()}}}},
        {{"name","incomplete"},{"symbol",2},{key,{{"status","computed"},{"uses",cases}}}},
        {{"name","absent"},{"symbol",3}},
        {{"name","array"},{"symbol",4},{key,cases}}
    })}};
    q=query("valid",{{"instruction",0},{"definition",0}});
    require(q.at("functions")[0].at(key)==J::array({cases[0]}),"invalid kind or malformed definition matched");
    require(query("valid",{{"definition",4294967295u}}).at("functions")[0].at(key).empty(),"sentinel definition matched");
    for(const auto& [name,state]:{std::pair{"empty","computed"},std::pair{"incomplete","unavailable"},std::pair{"absent","absent"},std::pair{"array","unsupported"}}){
        q=query(name,J::object());
        require(q.at("functions")[0].at(key).empty()&&q.at("coverage")[0].at(key)==state,"stage availability");
    }
}
