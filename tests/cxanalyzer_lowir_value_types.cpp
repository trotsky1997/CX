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
    const char* key="lowirValueTypes";
    bool temp0=false,slot0=false,pointer=false,definition=false;
    for(const char* name:{"clean_locals","unknown_local"}){
        const J* f=nullptr;
        for(const auto& x:report.at("functions"))if(x.at("name")==name)f=&x;
        require(f,"actual function missing");
        const auto& stage=f->at("types"); const auto& rows=stage.at("rows");
        require(stage.at("status")=="computed"&&stage.at("cpuOnly")==true&&!stage.contains("completed"),"actual CPU type stage");
        const J metadata={{"status",stage.at("status")},{"device",stage.at("device")},{"cpuOnly",stage.at("cpuOnly")}};
        auto q=query(name,J::object());
        require(q.at("functions")[0].at(key)==rows,"actual typed rows missing");
        require(q.at("coverage")[0].at(key)=="computed"&&q.at("coverage")[0].at("lowirValueTypesDetails")==metadata,"coverage metadata lost");
        for(const auto& row:rows){
            const auto source=row.at("source"),index=row.at("index");
            if(source=="temporary"||source=="slot"){
                const char* selector=source=="temporary"?"temporary":"slot";
                J expected=J::array();
                for(const auto& r:rows)if(r.at("source")==source&&r.at("index")==index)expected.push_back(r);
                q=query(name,{{selector,index}});
                require(q.at("functions")[0].at(key)==expected,"source namespace identity");
                require(q.at("coverage")[0].at("lowirValueTypesDetails")==metadata,"filtered type stage metadata changed");
                if(source=="temporary"&&index==0)temp0=true;
                if(source=="slot"&&index==0)slot0=true;
                if(source=="temporary"&&row.at("definition").is_number_unsigned()){
                    definition=true;
                    require(query(name,{{"temporary",index},{"definition",row.at("definition")}}).at("functions")[0].at(key)==J::array({row}),"explicit defining instruction selection");
                }
            }
            if(row.at("kind")=="ptr"){pointer=true;require(row.at("integerQuery").at("supported")==false,"pointer integer query inferred");}
        }
        require(query(name,{{"instruction",0}}).at("functions")[0].at(key).empty(),"type row inferred use instruction");
        require(query(name,{{"temporary",0},{"slot",0}}).at("functions")[0].at(key).empty(),"temp/slot collision");
    }
    require(temp0&&slot0&&pointer&&definition,"actual typed cases missing");
    const J rows=J::array({
        {{"source","temporary"},{"index",0},{"definition",0}},{{"source","parameter"},{"index",0},{"definition",0}},
        {{"source","slot"},{"index",0},{"definition",0}},{{"source","temporary"},{"index",0.0},{"definition",0.0}},
        {{"source","temporary"},{"index",4294967295u},{"definition",4294967295u}},{{"source","result"},{"index",0}}
    });
    report={{"factsSchema","cxc.lowir-facts.v1"},{"functions",J::array({
        {{"name","valid"},{"symbol",0},{"types",{{"status","computed"},{"rows",rows}}}},
        {{"name","empty"},{"symbol",1},{"types",{{"status","computed"},{"rows",J::array()}}}},
        {{"name","incomplete"},{"symbol",2},{"types",{{"status","computed"},{"completed",false},{"rows",rows}}}},
        {{"name","unavailable"},{"symbol",3},{"types",{{"status","unsupported"},{"rows",rows}}}},
        {{"name","absent"},{"symbol",4}},
        {{"name","array"},{"symbol",5},{"types",rows}}
    })}};
    auto q=query("valid",{{"temporary",0},{"definition",0}});
    require(q.at("functions")[0].at(key)==J::array({rows[0]}),"invalid source or malformed ID matched");
    require(query("valid",{{"slot",0}}).at("functions")[0].at(key)==J::array({rows[2]}),"slot namespace");
    require(query("valid",{{"temporary",4294967295u}}).at("functions")[0].at(key).empty(),"sentinel matched");
    for(const auto& [name,state]:{std::pair{"empty","computed"},std::pair{"incomplete","unavailable"},std::pair{"unavailable","unavailable"},std::pair{"absent","absent"},std::pair{"array","unsupported"}}){
        q=query(name,J::object());require(q.at("functions")[0].at(key).empty()&&q.at("coverage")[0].at(key)==state,"stage availability");
    }
}
