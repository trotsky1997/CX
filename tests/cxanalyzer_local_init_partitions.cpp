// SPDX-License-Identifier: Apache-2.0
#include <cx/analyzer/memory_region_query.hpp>
#include <cx/json_profile.hpp>
#include <fstream>
#include <stdexcept>
using J=nlohmann::json;
using cx::analyzer::memory_region_query;
void require(bool c,const char* m){if(!c)throw std::runtime_error(m);}
int main(int argc,char**argv) {
    require(argc==2,"facts path"); std::ifstream s(argv[1]); J report;s>>report;
    const char* key="localInitializationPartitions";
    auto query=[&](const char* name,J filter){
        filter["function"]=name;
        auto q=memory_region_query(report,filter);
        require(q.at("functions").size()==1,"function selected");
        require(q.at("provesNoAlias")==false,"unexpected proof");
        return q;
    };
    auto source=[&](const char* name)->J{
        for(const auto& f:report.at("functions"))if(f.at("name")==name)return f.at("localInitialization");
        throw std::runtime_error("actual source missing");
    };
    const auto stage=source("clean_locals");
    require(stage.at("status")=="computed"&&stage.at("completed")==true&&!stage.at("partitions").empty(),"actual complete partitions needed");
    auto q=query("clean_locals",J::object());
    require(q.at("functions")[0].at(key)==stage.at("partitions"),"actual partition rows missing");
    require(q.at("coverage")[0].at(key)=="computed","actual computed coverage");
    for(const auto& part:stage.at("partitions")) for(const auto& slot:part.at("slots")){
        J expected=J::array();
        for(const auto& p:stage.at("partitions"))for(const auto& candidate:p.at("slots"))if(candidate==slot){expected.push_back(p);break;}
        require(query("clean_locals",{{"slot",slot}}).at("functions")[0].at(key)==expected,"explicit partition member selection");
    }
    for(auto selector:{"instruction","temporary","definition"})
        require(query("clean_locals",{{selector,0}}).at("functions")[0].at(key).empty(),"inferred instruction/temp/definition");
    const auto unsupported=source("unknown_local");
    require(unsupported.at("status")!="computed","actual alias rejection missing");
    q=query("unknown_local",J::object());
    require(q.at("coverage")[0].at(key)=="unavailable"&&q.at("functions")[0].at(key).empty(),"unsupported stage projected");
    // Independent malformed controls, not a simulated producer.
    report={{"factsSchema","cxc.lowir-facts.v1"},{"functions",J::array({
        {{"name","valid"},{"symbol",0},{"localInitialization",{{"status","computed"},{"completed",true},{"partitions",J::array({
            {{"slots",J::array({0})}},{{"slots",J::array({nullptr,"0",0.0,4294967295u})},{"slot",0}},{{"slot",0}}
        })}}}},
        {{"name","empty"},{"symbol",1},{"localInitialization",{{"status","computed"},{"completed",true},{"partitions",J::array()}}}},
        {{"name","incomplete"},{"symbol",2},{"localInitialization",{{"status","computed"},{"partitions",J::array({{{"slots",J::array({0})}}})}}}},
        {{"name","absent"},{"symbol",3}},
        {{"name","array"},{"symbol",4},{"localInitialization",J::array({{{"slots",J::array({0})}}})}}
    })}};
    q=query("valid",{{"slot",0}});
    require(q.at("functions")[0].at(key).size()==1,"malformed slot member selected");
    require(query("valid",{{"slot",4294967295u}}).at("functions")[0].at(key).empty(),"sentinel selected");
    for(const auto& [name,state]:{std::pair{"empty","computed"},std::pair{"incomplete","unavailable"},std::pair{"absent","absent"},std::pair{"array","unsupported"}}){
        q=query(name,J::object());
        require(q.at("functions")[0].at(key).empty()&&q.at("coverage")[0].at(key)==state,"coverage state");
    }
}
