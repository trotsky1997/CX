// SPDX-License-Identifier: Apache-2.0
#include <cx/analyzer/memory_region_query.hpp>
#include <cx/json_profile.hpp>
#include <fstream>
#include <stdexcept>
#include <string>
using Json=nlohmann::json;
using cx::analyzer::memory_region_query;

namespace {
void require(bool value,const char* reason) { if(!value)throw std::runtime_error(reason); }
const Json& function(const Json& report,const std::string& name) {
    for(const auto& f:report.at("functions")) if(f.at("name")==name)return f;
    throw std::runtime_error("missing compiler function: "+name);
}
Json result(const Json& report,const Json& filters) {
    const auto q=memory_region_query(report,filters);
    require(q.at("functions").size()==1,"function selection failed");
    require(q.at("status")=="reported-subset"&&q.at("provesNoAlias")==false,"unsupported proof claim");
    return q;
}
const Json& same_slot(const Json& f,bool same) {
    for(const auto& row:f.at("copyLifetimeEffects"))
        if(row.contains("sameSlot")&&row.at("sameSlot")==same)return row;
    throw std::runtime_error("missing actual copy slot comparison");
}
}
int main(int argc,char** argv) {
    require(argc==2,"usage: cxanalyzer_memory_copy_regions ACTUAL_CXC_FACTS");
    std::ifstream stream(argv[1]);require(bool(stream),"cannot read actual facts");
    Json report;stream>>report;
    require(report.at("factsSchema")=="cxc.lowir-facts.v1","schema mismatch");
    for(const auto* name:{"distinct_slots","exact_fields","dynamic_field"}) {
        const auto& original=function(report,name);
        require(original.contains("memoryInitialization")&&original.contains("copyLifetimeEffects"),"missing actual producer collections");
        const auto q=result(report,{{"function",name}});
        for(const auto* collection:{"memoryInitialization","copyLifetimeEffects"}) {
            require(q.at("functions")[0].at(collection)==original.at(collection),"rows not preserved");
            require(q.at("coverage")[0].at(collection)=="reported","wrong coverage");
        }
    }
    const auto& sep=same_slot(function(report,"distinct_slots"),false);
    const auto src=sep.at("sourceRange").at("slot"),dst=sep.at("destinationRange").at("slot");
    require(src.is_number()&&dst.is_number()&&src!=dst,"distinct actual slot identity");
    auto q=result(report,{{"function","distinct_slots"},{"instruction",sep.at("instruction")},{"slot",src}});
    require(q.at("functions")[0].at("copyLifetimeEffects")==Json::array({sep}),"source slot filter");
    require(q.at("functions")[0].at("memoryInitialization").empty(),"source-only slot falsely matched destination init");
    q=result(report,{{"function","distinct_slots"},{"instruction",sep.at("instruction")},{"slot",dst}});
    require(q.at("functions")[0].at("copyLifetimeEffects")==Json::array({sep}),"destination slot filter");
    require(q.at("functions")[0].at("memoryInitialization").size()==1,"destination init not selected");

    const auto& exact=same_slot(function(report,"exact_fields"),true);
    require(exact.at("sameRange")==false&&exact.at("sourceRange").at("offset")==0&&
            exact.at("destinationRange").at("offset")==32,"actual fixed field facts missing");
    q=result(report,{{"function","exact_fields"},{"instruction",exact.at("instruction")},
                     {"slot",exact.at("sourceRange").at("slot")}});
    require(q.at("functions")[0].at("copyLifetimeEffects")==Json::array({exact}),"exact nested slot/instruction");
    const auto& dynamic=same_slot(function(report,"dynamic_field"),true);
    require(!dynamic.contains("sameRange")&&!dynamic.at("destinationRange").contains("offset"),"actual dynamic fact unexpectedly known");
    q=result(report,{{"function","dynamic_field"},{"instruction",dynamic.at("instruction")},
                     {"slot",dynamic.at("sourceRange").at("slot")}});
    require(q.at("functions")[0].at("copyLifetimeEffects")==Json::array({dynamic}),"dynamic uncertainty not preserved");
    require(q.at("functions")[0].at("memoryInitialization").empty(),"fabricated dynamic init");

    // Independent projection edge cases, not a compiler producer simulation.
    const Json projections={{"factsSchema","cxc.lowir-facts.v1"},{"materialId","scope"},
        {"functions",Json::array({
            {{"name","unknown"},{"symbol",3},{"copyLifetimeEffects",Json::array({
                {{"instruction",7},{"slot",4},{"sourceRange",{{"slot",nullptr}}},{"destinationRange",{{"slot",nullptr}}}},
                {{"instruction",8},{"sourceRange",{{"slot",0}}},{"destinationRange",{{"slot",nullptr}}}},
                {{"instruction",9},{"sourceRange",{{"slot","0"}}}}
            })}},
            {{"name","empty"},{"symbol",4},{"memoryInitialization",Json::array()}}
        })}};
    q=result(projections,{{"function","unknown"},{"materialId","scope"},{"slot",0}});
    require(q.at("functions")[0].at("copyLifetimeEffects").size()==1&&
            q.at("functions")[0].at("copyLifetimeEffects")[0].at("instruction")==8,"unknown/malformed matches slot zero");
    require(q.at("coverage")[0].at("memoryInitialization")=="absent","absent init turned into reported");
    q=result(projections,{{"function","unknown"},{"slot",4}});
    require(q.at("functions")[0].at("copyLifetimeEffects").empty(),"spoofed flat slot matched");
    q=result(projections,{{"function","empty"}});
    require(q.at("coverage")[0].at("memoryInitialization")=="reported"&&
            q.at("functions")[0].at("memoryInitialization").empty(),"empty report not distinct from absent");
    require(memory_region_query(projections,{{"materialId","other"}}).at("status")=="unknown","cross-material query");
}
