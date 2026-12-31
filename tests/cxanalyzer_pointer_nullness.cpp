// SPDX-License-Identifier: Apache-2.0
#include <cx/analyzer/lowir_range_query.hpp>
#include <cx/json_profile.hpp>
#include <fstream>
#include <stdexcept>
using J=nlohmann::json;
using cx::analyzer::lowir_range_query;
void require(bool c,const char* m){if(!c)throw std::runtime_error(m);}
int main(int argc,char**argv){
    require(argc==2,"facts path"); std::ifstream s(argv[1]);J report;s>>report;
    const auto query=[&](const char* name,J filter){
        filter["function"]=name;auto q=lowir_range_query(report,filter,100000);
        require(q.at("functions").size()==1,"function selected");
        require(q.at("typeCompatibilityInferred")==false,"inferred type");
        return q.at("functions")[0];
    };
    const J* original=nullptr;
    for(const auto& f:report.at("functions"))if(f.at("name")=="nonadjacent_copy")original=&f;
    require(original,"actual function missing");
    const auto& stage=original->at("pointerNullness");
    require(stage.at("status")=="computed"&&stage.at("completed")==true&&!stage.at("rows").empty(),"actual pointer stage unavailable");
    auto q=query("nonadjacent_copy",J::object());
    require(q.at("pointerNullness")==stage.at("rows"),"raw pointer states missing");
    require(q.at("coverage").at("pointerNullness").at("status")=="computed","coverage");
    require(q.at("nullBranchEdges")==original->at("nullBranchEdges"),"other category changed");
    bool local=false,unknown=false;
    for(const auto& row:stage.at("rows")){
        local|=row.at("state")==2;
        unknown|=row.at("state")==0;
        require(query("nonadjacent_copy",{{"temp",row.at("temporary")}}).at("pointerNullness")==J::array({row}),"exact temp state selection");
    }
    require(local&&unknown,"actual known and unknown states required");
    // Separate projection controls, not a simulated producer.
    report={{"factsSchema","cxc.lowir-facts.v1"},{"functions",J::array({
        {{"name","valid"},{"symbol",0},{"pointerNullness",{{"status","computed"},{"completed",true},{"rows",J::array({
            {{"temporary",0},{"state",0}},{{"temporary",nullptr},{"temp",0},{"state",2}},{{"temp",0}},{{"temporary",0.0}},{{"temporary",4294967295u}}
        })},{"dereferences",J::array({{{"temporary",0}}})}}}},
        {{"name","empty"},{"symbol",1},{"pointerNullness",{{"status","computed"},{"completed",true},{"rows",J::array()}}}},
        {{"name","incomplete"},{"symbol",2},{"pointerNullness",{{"status","computed"},{"rows",J::array({{{"temporary",0}}})}}}},
        {{"name","absent"},{"symbol",3}},
        {{"name","array"},{"symbol",4},{"pointerNullness",J::array({{{"temporary",0}}})}},
        {{"name","budget"},{"symbol",5},{"pointerNullness",{{"status","computed"},{"completed",true},{"rows",J::array({{{"temporary",0}},{{"temporary",1}}})}}}}
    })}};
    q=query("valid",{{"temp",0}});
    require(q.at("pointerNullness")==J::array({{{"temporary",0},{"state",0}}}),"malformed or legacy temp matched");
    require(query("valid",{{"temp",4294967295u}}).at("pointerNullness").empty(),"absent sentinel matched");
    for(const auto& [name,state]:{std::pair{"empty","computed"},std::pair{"incomplete","unavailable"},std::pair{"absent","absent"},std::pair{"array","unsupported"}}){
        q=query(name,J::object());
        require(q.at("pointerNullness").empty()&&q.at("coverage").at("pointerNullness").at("status")==state,"coverage state");
    }
    q=query("budget",{{"maxRecords",1}});
    require(q.at("pointerNullness").size()==1&&q.at("coverage").at("pointerNullness").at("truncated")==true,"record budget not obeyed");
}
