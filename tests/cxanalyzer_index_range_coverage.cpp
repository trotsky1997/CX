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
        require(q.at("functions").size()==1&&q.at("provesNoAlias")==false,"function/proof");
        return q;
    };
    const char* key="indexRanges";const J* f=nullptr;
    for(const auto& x:report.at("functions"))if(x.at("name")=="indexed_copy")f=&x;
    require(f,"actual function missing");
    const auto& batch=f->at("indexRangeBatch");const auto& rows=f->at(key);
    require(batch.at("status")=="computed"&&batch.at("completed")==true,"real computed batch required");
    auto q=query("indexed_copy",J::object());
    require(q.at("functions")[0].at(key)==rows,"actual index range rows missing");
    require(q.at("coverage")[0].at(key)=="computed"&&q.at("coverage")[0].at("indexRangeBatch")==batch,"raw coverage lost");
    bool fixed=false,dynamic=false,unknownSlot=false;
    for(const auto& row:rows){
        const auto instruction=row.at("instruction");
        auto selected=query("indexed_copy",{{"instruction",instruction}});
        require(selected.at("functions")[0].at(key)==J::array({row}),"exact instruction");
        require(selected.at("coverage")[0].at("indexRangeBatch")==batch,"filtered metadata changed");
        if(row.at("status")==1)fixed=true;
        if(row.at("status")==0){
            dynamic=true;
            if(row.at("slot").is_null()){
                unknownSlot=true;
                require(query("indexed_copy",{{"instruction",instruction},{"slot",0}}).at("functions")[0].at(key).empty(),"unknown slot fabricated zero");
            }
        }
        if(row.at("slot").is_number_unsigned())
            require(query("indexed_copy",{{"instruction",instruction},{"slot",row.at("slot")}}).at("functions")[0].at(key)==J::array({row}),"exact slot selection");
    }
    require(fixed&&dynamic&&unknownSlot,"actual fixed/dynamic/unknown slot evidence missing");
    require(query("indexed_copy",{{"temporary",0}}).at("functions")[0].at(key).empty(),"fabricated temp");
    // Independent batch absence/completion and malformed controls.
    const J done={{"status","computed"},{"completed",true}};
    const J example=J::array({{{"instruction",0},{"slot",0},{"status",0}},{{"instruction",0.0},{"slot",0}},{{"instruction",0},{"slot",0.0}},{{"instruction",1},{"slot",4294967295u}}});
    report={{"factsSchema","cxc.lowir-facts.v1"},{"functions",J::array({
        {{"name","valid"},{"symbol",0},{"indexRangeBatch",done},{key,example}},
        {{"name","empty"},{"symbol",1},{"indexRangeBatch",done},{key,J::array()}},
        {{"name","incomplete"},{"symbol",2},{"indexRangeBatch",{{"status","computed"},{"completed",false}}},{key,example}},
        {{"name","missingBatch"},{"symbol",3},{key,example}},
        {{"name","missingRows"},{"symbol",4},{"indexRangeBatch",done}},
        {{"name","absent"},{"symbol",5}}
    })}};
    q=query("valid",{{"instruction",0},{"slot",0}});
    require(q.at("functions")[0].at(key).size()==1,"malformed numeric identity matched");
    require(query("valid",{{"slot",4294967295u}}).at("functions")[0].at(key).empty(),"sentinel matched");
    for(const auto& [name,status]:{std::pair{"empty","computed"},std::pair{"incomplete","unavailable"},std::pair{"missingBatch","unavailable"},std::pair{"missingRows","unsupported"},std::pair{"absent","absent"}}){
        q=query(name,J::object());
        require(q.at("functions")[0].at(key).empty()&&q.at("coverage")[0].at(key)==status,"stage availability");
    }
}
