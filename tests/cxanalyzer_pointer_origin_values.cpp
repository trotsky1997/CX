// SPDX-License-Identifier: Apache-2.0
#include <cx/analyzer/memory_region_query.hpp>
#include <cx/json_profile.hpp>
#include <fstream>
#include <stdexcept>
using J=nlohmann::json;
using cx::analyzer::memory_region_query;
void require(bool c, const char* m){if(!c)throw std::runtime_error(m);}
int main(int argc,char**argv) {
    require(argc==2,"facts path");
    std::ifstream s(argv[1]); J report; s>>report;
    const auto query=[&](const char* n,J filters){
        filters["function"]=n;
        auto q=memory_region_query(report,filters);
        require(q.at("functions").size()==1,"function selection");
        require(q.at("provesNoAlias")==false,"unexpected proof");
        return q;
    };
    const J* source=nullptr;
    for(const auto& f:report.at("functions"))if(f.at("name")=="nonadjacent_copy") source=&f;
    require(source,"actual function missing");
    auto& stage=source->at("pointerOrigins");
    require(stage.at("status")=="computed"&&stage.at("completed")==true,"actual stage unavailable");
    auto q=query("nonadjacent_copy",J::object());
    require(q.at("functions")[0].at("pointerOrigins")==stage.at("dereferences"),"legacy derefs changed");
    require(q.at("functions")[0].at("pointerOriginValues")==stage.at("rows"),"actual pointer value rows missing");
    require(q.at("coverage")[0].at("pointerOriginValues")=="computed","stage coverage");
    bool known=false,unknown=false;
    for(const auto& row:stage.at("rows")){
        q=query("nonadjacent_copy",{{"temporary",row.at("temp")}});
        require(q.at("functions")[0].at("pointerOriginValues")==J::array({row}),"reported temp selection");
        if(row.at("unknown")==true){require(row.at("origins").empty(),"fixture unknown origin unexpectedly populated"); unknown=true;}
        else if(!row.at("origins").empty()){known=true;}
    }
    require(known&&unknown,"actual known/unknown evidence missing");
    require(query("nonadjacent_copy",{{"slot",1}}).at("functions")[0].at("pointerOriginValues").empty(),"fabricated slot selector");
    require(query("nonadjacent_copy",{{"instruction",0}}).at("functions")[0].at("pointerOriginValues").empty(),"fabricated instruction selector");
    // Independent projections, not actual compiler evidence.
    report={{"factsSchema","cxc.lowir-facts.v1"},{"functions",J::array({
        {{"name","valid"},{"symbol",0},{"pointerOrigins",{{"status","computed"},{"completed",true},{"rows",J::array({
            {{"temp",0},{"unknown",true},{"origins",J::array()}},{{"temp",nullptr},{"temporary",0}},
            {{"temp",0.0}},{{"temp",4294967295u}}
        })},{"dereferences",J::array({{{"temporary",0}}})}}}},
        {{"name","empty"},{"symbol",1},{"pointerOrigins",{{"status","computed"},{"completed",true},{"rows",J::array()}}}},
        {{"name","incomplete"},{"symbol",2},{"pointerOrigins",{{"status","computed"},{"rows",J::array({{{"temp",0}}})}}}},
        {{"name","absent"},{"symbol",3}},
        {{"name","array"},{"symbol",4},{"pointerOrigins",J::array({{{"temp",0}}})}}
    })}};
    q=query("valid",{{"temporary",0}});
    require(q.at("functions")[0].at("pointerOriginValues").size()==1,"malformed temp matched");
    require(q.at("functions")[0].at("pointerOrigins").size()==1,"legacy deref matching");
    require(query("valid",{{"temporary",4294967295u}}).at("functions")[0].at("pointerOriginValues").empty(),"absent sentinel matched");
    for(const auto& [name,state]:{std::pair{"empty","computed"},std::pair{"incomplete","unavailable"},std::pair{"absent","absent"},std::pair{"array","unsupported"}}){
        q=query(name,J::object());
        require(q.at("functions")[0].at("pointerOriginValues").empty(),"unexpected rows");
        require(q.at("coverage")[0].at("pointerOriginValues")==state,"coverage state");
    }
}
