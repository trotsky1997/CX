// SPDX-License-Identifier: Apache-2.0
#include <cx/analyzer/memory_region_query.hpp>
#include <cx/json_profile.hpp>
#include <fstream>
#include <stdexcept>
using J=nlohmann::json;
using cx::analyzer::memory_region_query;
void require(bool c,const char* m){if(!c)throw std::runtime_error(m);}
int main(int argc,char**argv) {
    require(argc==2,"facts path");std::ifstream s(argv[1]);J report;s>>report;
    const auto query=[&](const char* name,J filter){
        filter["function"]=name;auto q=memory_region_query(report,filter);
        require(q.at("functions").size()==1&&q.at("provesNoAlias")==false,"function/proof");
        return q;
    };
    const char* key="memoryCopies";
    const J* f=nullptr;
    for(const auto& x:report.at("functions"))if(x.at("name")=="copy_and_zero")f=&x;
    require(f,"actual function missing");
    const auto& source=f->at(key);
    auto q=query("copy_and_zero",J::object());
    require(q.at("functions")[0].at(key)==source,"raw copy observations missing");
    require(q.at("coverage")[0].at(key)=="reported","coverage");
    bool zero=false,copy=false;
    for(const auto& r:source){
        const auto instr=r.at("instruction");
        require(query("copy_and_zero",{{"instruction",instr}}).at("functions")[0].at(key)==J::array({r}),"instruction selected");
        require(r.at("extentKnown")==true&&r.at("bytes")==32,"actual known extent needed");
        if(r.at("zeroInit")==true){
            zero=true;require(r.at("sourceKind")==0,"zero no source kind");
            const auto absent=r.at("sourceIndex");
            if(r.at("destinationKind")!=1||r.at("destinationIndex")!=absent)
                require(query("copy_and_zero",{{"instruction",instr},{"temporary",absent}}).at("functions")[0].at(key).empty(),"actual None index treated as temp");
        }
        else copy=true;
        for(const auto& [kind,index]:{std::pair{"sourceKind","sourceIndex"},std::pair{"destinationKind","destinationIndex"}}){
            if(r.at(kind)==1){
                const auto id=r.at(index);
                require(query("copy_and_zero",{{"instruction",instr},{"temporary",id}}).at("functions")[0].at(key)==J::array({r}),"typed temp selection");
                if(r.at("sourceKind")!=2&&r.at("destinationKind")!=2)
                    require(query("copy_and_zero",{{"instruction",instr},{"slot",id}}).at("functions")[0].at(key).empty(),"temp index treated as slot");
            }
        }
    }
    require(zero&&copy,"actual zero and copy rows needed");
    q=query("scalar",J::object());
    require(q.at("functions")[0].at(key).empty()&&q.at("coverage")[0].at(key)=="reported","scalar reported empty");
    // Independent typed collision and uncertainty controls.
    report={{"factsSchema","cxc.lowir-facts.v1"},{"functions",J::array({
        {{"name","controls"},{"symbol",0},{key,J::array({
            {{"instruction",0},{"sourceKind",1},{"sourceIndex",0},{"destinationKind",2},{"destinationIndex",0},{"extentKnown",false},{"bytes",0},{"overlap",0}},
            {{"instruction",1},{"sourceKind",0},{"sourceIndex",0},{"destinationKind",3},{"destinationIndex",0}},
            {{"instruction",2},{"sourceKind",1.0},{"sourceIndex",0},{"destinationKind",2},{"destinationIndex",0.0}},
            {{"instruction",3},{"sourceKind",1},{"sourceIndex",4294967295u},{"destinationKind",2},{"destinationIndex",4294967295u}},
            {{"instruction",4},{"sourceKind",2},{"sourceIndex",0},{"destinationKind",1},{"destinationIndex",9}}
        })}},
        {{"name","absent"},{"symbol",1}}
    })}};
    q=query("controls",{{"slot",0},{"temporary",0}});
    require(q.at("functions")[0].at(key).size()==1&&q.at("functions")[0].at(key)[0].at("instruction")==0,"typed intersection");
    require(q.at("functions")[0].at(key)[0].at("extentKnown")==false,"unknown extent fabricated");
    require(query("controls",{{"temporary",4294967295u}}).at("functions")[0].at(key).empty(),"sentinel matched");
    require(query("controls",{{"slot",0}}).at("functions")[0].at(key).size()==2,"slot kind matches");
    require(query("absent",J::object()).at("coverage")[0].at(key)=="absent","absent coverage");
}
