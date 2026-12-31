// SPDX-License-Identifier: Apache-2.0
#include <cx/analyzer/memory_region_query.hpp>
#include <cx/json_profile.hpp>
#include <fstream>
#include <stdexcept>
using J=nlohmann::json;
using cx::analyzer::memory_region_query;
void require(bool condition,const char* message){if(!condition)throw std::runtime_error(message);}
int main(int argc,char**argv){
    require(argc==2,"facts path");
    std::ifstream stream(argv[1]); J report; stream>>report;
    constexpr unsigned sentinel=4294967295u;
    const auto query=[&](J filter){
        filter["function"]="nonadjacent_copy";
        auto result=memory_region_query(report,filter);
        require(result.at("provesNoAlias")==false,"unexpected proof");
        require(result.at("coverage")[0].at("localMemoryRanges")=="reported","coverage");
        return result.at("functions")[0];
    };
    const J* original=nullptr;
    for(const auto& f:report.at("functions"))if(f.at("name")=="nonadjacent_copy") original=&f;
    require(original,"actual function missing");
    const auto raw=query(J::object());
    require(raw.at("localMemoryRanges")==original->at("localMemoryRanges"),"raw producer rows lost");
    require(raw.at("memoryTransferOverlap")==original->at("memoryTransferOverlap"),"transfer rows changed");
    bool missing=false,known=false,unknownTransfer=false;
    for(const auto& r:original->at("localMemoryRanges")){
        if(r.at("slot")==sentinel && r.at("temporary")==sentinel){
            missing=true;
            require(query({{"instruction",r.at("instruction")},{"slot",sentinel}}).at("localMemoryRanges").empty(),"sentinel matched as slot");
            require(query({{"instruction",r.at("instruction")},{"temporary",sentinel}}).at("localMemoryRanges").empty(),"sentinel matched as temporary");
        } else if(r.at("slot")!=sentinel && r.at("temporary")!=sentinel){
            known=true;
            require(query({{"instruction",r.at("instruction")},{"slot",r.at("slot")},{"temporary",r.at("temporary")}}).at("localMemoryRanges")==J::array({r}),"known IDs lost");
        }
    }
    for(const auto& r:original->at("memoryTransferOverlap"))if(r.at("sourceSlot").is_null()&&r.at("relation")==0){
        unknownTransfer=true;
        require(query({{"instruction",r.at("instruction")},{"slot",r.at("destinationSlot")}}).at("memoryTransferOverlap")==J::array({r}),"unknown transfer row lost");
        require(query({{"instruction",r.at("instruction")},{"slot",sentinel}}).at("memoryTransferOverlap").empty(),"unknown transfer slot fabricated");
    }
    require(missing&&known&&unknownTransfer,"actual required producer evidence absent");
    // Independent malformed and zero controls (not producer results).
    report={{"factsSchema","cxc.lowir-facts.v1"},{"functions",J::array({
        {{"name","nonadjacent_copy"},{"symbol",0},{"localMemoryRanges",J::array({
            {{"instruction",0},{"slot",nullptr},{"sourceSlot",0},{"temporary","0"},{"temp",0}},
            {{"instruction",1},{"slot",0},{"temporary",0}},
            {{"instruction",2},{"slot",0.0},{"temporary",0.0}}
        })}}})}};
    auto rows=query({{"slot",0},{"temporary",0}}).at("localMemoryRanges");
    require(rows.size()==1&&rows[0].at("instruction")==1,"unknown or malformed spoofed zero identity");
}
