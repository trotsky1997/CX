// SPDX-License-Identifier: Apache-2.0
#include <cx/analyzer/lifetime_timeline.hpp>
#include <fstream>
#include <stdexcept>
using cx::analyzer::Json;
using cx::analyzer::lifetime_timeline_query;
namespace {
void require(bool v,const char* msg){if(!v)throw std::runtime_error(msg);}
const Json& function(const Json& report,const char* name){
    for(const auto& f:report.at("functions"))if(f.at("name")==name)return f;
    throw std::runtime_error("missing actual CXC function");
}
const Json& coverage(const Json& query,const char* stage){
    for(const auto& c:query.at("coverage"))if(c.at("stage")==stage)return c;
    throw std::runtime_error("coverage stage omitted");
}
}
int main(int argc,char** argv){
    require(argc==2,"usage: cxanalyzer_lifetime_temp_query ACTUAL_FACTS");
    std::ifstream in(argv[1]);require(bool(in),"missing actual facts");Json report;in>>report;
    require(report.at("factsSchema")=="cxc.lowir-facts.v1","schema");
    for(const char* name:{"return_parameter","return_global"}){
        const auto& f=function(report,name);const auto& rows=f.at("returnPointerOrigins");
        require(rows.size()==1&&rows[0].contains("temporary"),"missing producer temporary");
        const auto& row=rows[0];
        const auto q=lifetime_timeline_query(report,{{"function",name},{"temp",row.at("temporary")}});
        unsigned found=0;
        for(const auto& event:q.at("events"))if(event.at("stage")=="returnPointerOrigins"){
            ++found;require(event.at("record")==row&&event.at("recordIndex")==0,"producer row altered");
        }
        require(found==1&&q.at("status")=="reported","actual returned-pointer temporary lost");
        require(q.at("orderingInferred")==false,"fabricated chronological ordering");
        require(coverage(q,"returnPointerOrigins").at("status")=="reported","provided array coverage");
    }
    const auto empty=lifetime_timeline_query(report,{{"function","scalar_only"}});
    require(function(report,"scalar_only").at("returnPointerOrigins").empty(),"expected producer empty array");
    require(coverage(empty,"returnPointerOrigins").at("status")=="reported"&&
            coverage(empty,"returnPointerOrigins").at("recordCount")==0,"empty report not represented");
    for(const auto& event:empty.at("events"))require(event.at("stage")!="returnPointerOrigins","fabricated empty event");

    // Separate projection controls: malformed producer field does not
    // match numeric identity, and absence differs from reported emptiness.
    Json controls={{"functions",Json::array({
        {{"name","absent"}},
        {{"name","malformed"},{"returnPointerOrigins",Json::array({
            {{"temporary",nullptr},{"temp",0}},{{"temporary","0"}},{{"temporary",0}},{{"temporary",1}}
        })}}
    })}};
    auto q=lifetime_timeline_query(controls,{{"function","absent"}});
    require(coverage(q,"returnPointerOrigins").at("reason")=="stage-not-reported","absent stage changed");
    q=lifetime_timeline_query(controls,{{"function","malformed"},{"temp",0}});
    require(q.at("events").size()==1&&q.at("events")[0].at("recordIndex")==2,"unknown/string falsely matched zero");
    require(coverage(q,"returnPointerOrigins").at("recordCount")==4,"coverage count filtered");
    Json stage={{"functions",Json::array({{{"name","stage"},
        {"stackLifetime",{{"status","computed"},{"completed",true},{"observations",Json::array({{{"temporary",2}}})}}},
        {"liveAliases",{{"status","computed"},{"completed",true},{"rows",Json::array({{{"temporary",2}}})}}},
        {"localOwnership",Json::array({{{"temporary",2}},{{"temp",2}}})}}})}};
    q=lifetime_timeline_query(stage,{{"function","stage"},{"temp",2}});
    require(q.at("events").size()==3,"known producer spelling or legacy temp failed");
    require(q.at("events")[0].at("stage")=="stackLifetime"&&q.at("events")[1].at("stage")=="liveAliases"&&
            q.at("events")[2].at("stage")=="localOwnership"&&q.at("events")[2].at("recordIndex")==1,
            "selector extended to unrelated stage or ordering changed");
}
