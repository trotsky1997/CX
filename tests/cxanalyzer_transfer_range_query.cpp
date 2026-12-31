// SPDX-License-Identifier: Apache-2.0
#include <cx/analyzer/memory_region_query.hpp>
#include <cx/json_profile.hpp>
#include <fstream>
#include <stdexcept>
using J=nlohmann::json;
using cx::analyzer::memory_region_query;
void require(bool condition, const char* message) { if(!condition) throw std::runtime_error(message); }
int main(int argc,char**argv) {
    require(argc==2,"facts path"); std::ifstream s(argv[1]); J report; s>>report;
    const auto query=[&](const char* name,J filter){
        filter["function"]=name;
        auto q=memory_region_query(report,filter);
        require(q.at("functions").size()==1,"function selected");
        require(q.at("coverage")[0].at("memoryTransferOverlap")=="reported","coverage");
        require(q.at("provesNoAlias")==false,"unexpected proof");
        return q.at("functions")[0];
    };
    const auto get=[&](const char* name)->J{
        for(const auto& f:report.at("functions")) if(f.at("name")==name) return f;
        throw std::runtime_error("missing function");
    };
    bool disjoint=false,same=false,unknown=false;
    for(const char* name:{"nonadjacent_copy","self_copy","indexed_copy"}){
        const auto original=get(name);
        require(query(name,J::object()).at("memoryTransferOverlap")==original.at("memoryTransferOverlap"),"raw rows changed");
        for(const auto& row:original.at("memoryTransferOverlap")){
            if(!row.at("sameSlot").get<bool>()) continue;
            const auto rel=row.at("relation");
            if(std::string(name)=="indexed_copy"){
                require(rel==0&&!row.contains("destinationOffset"),"dynamic unknown not present");
                const auto q=query(name,{{"instruction",row.at("instruction")},{"transferRelation",0}});
                require(q.at("memoryTransferOverlap")==J::array({row}),"explicit unknown relation lost");
                require(query(name,{{"instruction",row.at("instruction")},{"transferDestinationOffset",0}}).at("memoryTransferOverlap").empty(),"missing offset matched zero");
                unknown=true;
            } else {
                require(row.contains("sourceOffset")&&row.contains("destinationOffset"),"known transfer offsets missing");
                if(std::string(name)=="nonadjacent_copy"){require(rel==1,"disjoint relation");disjoint=true;}
                else {require(rel==2,"same-range relation");same=true;}
                auto q=query(name,{{"transferSourceOffset",row.at("sourceOffset")},{"transferDestinationOffset",row.at("destinationOffset")},{"transferRelation",rel}});
                require(q.at("memoryTransferOverlap")==J::array({row}),"exact tuple selector");
                require(q.at("localMemoryRanges").empty()&&q.at("copyLifetimeEffects").empty()&&q.at("localAliasPairs").empty(),"unrelated collection matched transfer selector");
                require(query(name,{{"transferSourceOffset",row.at("sourceOffset")},{"transferRelation",0}}).at("memoryTransferOverlap").empty(),"wrong relation matched");
            }
        }
    }
    require(disjoint&&same&&unknown,"actual expected range evidence absent");
    // Independent projection controls, not simulated compiler output.
    report={{"factsSchema","cxc.lowir-facts.v1"},{"functions",J::array({
        {{"name","controls"},{"symbol",0},{"memoryTransferOverlap",J::array({
            {{"instruction",0},{"sourceOffset",nullptr},{"destinationOffset",0},{"relation",0}},
            {{"instruction",1},{"sourceOffset",0},{"destinationOffset",0},{"relation",0}},
            {{"instruction",2},{"sourceOffset",0.0},{"destinationOffset",0},{"relation",0}},
            {{"instruction",3},{"sourceOffset",0},{"destinationOffset",0},{"relation","0"}}
        })},{"localAliasPairs",{{"rows",J::array({{{"relation",0}}})},{"truncated",false}}}}
    })}};
    auto q=query("controls",{{"transferSourceOffset",0},{"transferDestinationOffset",0},{"transferRelation",0}});
    require(q.at("memoryTransferOverlap").size()==1&&q.at("memoryTransferOverlap")[0].at("instruction")==1,"malformed or missing identity matched");
    require(q.at("localAliasPairs").empty(),"other relation enum matched");
    bool rejected=false;try{query("controls",{{"transferRelation",0.0}});}catch(const std::invalid_argument&){rejected=true;}
    require(rejected,"invalid selector accepted");
}
