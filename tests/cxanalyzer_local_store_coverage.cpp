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
        filter["function"]=name;
        auto q=memory_region_query(report,filter);
        require(q.at("functions").size()==1,"function selected");
        require(q.at("provesNoAlias")==false,"unexpected proof");
        return q;
    };
    const J* original=nullptr;
    for(const auto& f:report.at("functions"))if(f.at("name")=="nonadjacent_copy")original=&f;
    require(original,"actual function missing");
    const auto& stage=original->at("localStoreLiveness");
    require(stage.at("scope")=="direct-local-within-block"&&!stage.at("unsupported").empty()&&!stage.at("stores").empty(),"actual partial scope evidence required");
    const J details={{"scope",stage.at("scope")},{"unsupported",stage.at("unsupported")}};
    auto q=query("nonadjacent_copy",J::object());
    require(q.at("functions")[0].at("localStoreLiveness")==stage.at("stores"),"original store records changed");
    require(q.at("coverage")[0].at("localStoreLivenessDetails")==details,"actual scope or unsupported IDs lost");
    require(q.at("coverage")[0].at("localStoreLiveness")=="reported","legacy coverage");
    for(const auto& r:stage.at("stores")){
        q=query("nonadjacent_copy",{{"instruction",r.at("instruction")}});
        require(!q.at("functions")[0].at("localStoreLiveness").empty(),"known observed store lost");
        require(q.at("coverage")[0].at("localStoreLivenessDetails")==details,"filtered coverage lost unsupported");
    }
    q=query("nonadjacent_copy",{{"instruction",4294967294u}});
    require(q.at("functions")[0].at("localStoreLiveness").empty()&&q.at("coverage")[0].at("localStoreLivenessDetails")==details,"empty query falsely loses evidence");
    // Independent controls: no fabricated producer metadata.
    report={{"factsSchema","cxc.lowir-facts.v1"},{"functions",J::array({
        {{"name","absent"},{"symbol",0}},
        {{"name","empty"},{"symbol",1},{"localStoreLiveness",{{"stores",J::array()}}}},
        {{"name","reportedEmpty"},{"symbol",2},{"localStoreLiveness",{{"stores",J::array()},{"unsupported",J::array()}}}},
        {{"name","incomplete"},{"symbol",3},{"localStoreLiveness",{{"status","computed"},{"completed",false},{"scope","limited"},{"truncated",true},{"unsupported",nullptr},{"stores",J::array({{{"instruction",0}}})}}}},
        {{"name","legacyArray"},{"symbol",4},{"localStoreLiveness",J::array()}}
    })}};
    q=query("absent",J::object());
    require(!q.at("coverage")[0].contains("localStoreLivenessDetails")&&q.at("coverage")[0].at("localStoreLiveness")=="absent","absent metadata fabricated");
    q=query("empty",J::object());
    require(q.at("coverage")[0].at("localStoreLivenessDetails")==J::object(),"unknown unsupported fabricated empty");
    q=query("reportedEmpty",J::object());
    require(q.at("coverage")[0].at("localStoreLivenessDetails").at("unsupported")==J::array(),"explicit empty lost");
    q=query("incomplete",J::object());
    require(q.at("functions")[0].at("localStoreLiveness").empty()&&q.at("coverage")[0].at("localStoreLiveness")=="unavailable","incomplete rows projected");
    require(q.at("coverage")[0].at("localStoreLivenessDetails")==J({{"status","computed"},{"completed",false},{"scope","limited"},{"truncated",true},{"unsupported",nullptr}}),"raw unavailable metadata changed");
    require(!query("legacyArray",J::object()).at("coverage")[0].contains("localStoreLivenessDetails"),"legacy metadata fabricated");
}
