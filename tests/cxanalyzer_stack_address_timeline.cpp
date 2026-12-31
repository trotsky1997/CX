// SPDX-License-Identifier: Apache-2.0
#include <cx/analyzer/lifetime_timeline.hpp>
#include <cx/json_profile.hpp>
#include <fstream>
#include <stdexcept>
using J=nlohmann::json;
using cx::analyzer::lifetime_timeline_query;
void require(bool c,const char* m){if(!c)throw std::runtime_error(m);}
int main(int argc,char**argv){
    require(argc==2,"facts path"); std::ifstream s(argv[1]); J report;s>>report;
    const auto query=[&](const char* name,J filter){
        filter["function"]=name;
        auto q=lifetime_timeline_query(report,filter);
        require(q.at("orderingInferred")==false,"inferred ordering");
        return q;
    };
    const auto rows=[](const J& q){
        J out=J::array();for(const auto& e:q.at("events"))if(e.at("stage")=="stackAddressStores")out.push_back(e);return out;
    };
    const auto count=[](const J& q)->J{
        for(const auto& c:q.at("coverage"))if(c.at("stage")=="stackAddressStores")return c;
        throw std::runtime_error("stage coverage missing");
    };
    bool known=false,unknown=false;
    for(const char* name:{"store_global","store_unknown","no_store"}){
        const J* f=nullptr;
        for(const auto& x:report.at("functions"))if(x.at("name")==name)f=&x;
        require(f,"actual function missing");
        const auto& original=f->at("stackAddressStores");
        auto q=query(name,J::object());auto events=rows(q);
        require(events.size()==original.size(),"producer rows lost");
        auto coverage=count(q);
        require(coverage.at("status")=="reported"&&coverage.at("recordCount")==original.size(),"coverage count");
        for(std::size_t i=0;i<original.size();++i){
            const auto& r=original[i];
            require(events[i].at("recordIndex")==i&&events[i].at("record")==r,"exact raw indexed observation");
            require(rows(query(name,{{"slot",r.at("slot")},{"temp",r.at("valueTemp")}})).at(0).at("record")==r,"value and slot selection");
            if(r.at("addressTemp").is_number_unsigned()&&r.at("addressTemp")!=r.at("valueTemp"))
                require(rows(query(name,{{"temp",r.at("addressTemp")}})).empty(),"destination temp conflated with stored value");
            if(r.at("symbol").is_null()){require(r.at("destination")==1,"unknown destination code");unknown=true;}
            else {require(r.at("destination")==0,"global destination code");known=true;}
        }
        if(std::string(name)=="no_store")require(original.empty(),"no-store control");
    }
    require(known&&unknown,"actual global and unknown destination evidence missing");
    // Separate malformed controls, not compiler output.
    report={{"functions",J::array({
        {{"name","control"},{"symbol",0},{"stackAddressStores",J::array({
            {{"slot",0},{"valueTemp",0},{"addressTemp",7},{"symbol",nullptr}},
            {{"slot",0},{"valueTemp",nullptr},{"temp",0},{"addressTemp",0}},
            {{"slot",0.0},{"valueTemp",0}},{{"slot",0},{"valueTemp",0.0}},
            {{"slot",4294967295u},{"valueTemp",4294967295u}}
        })}},
        {{"name","absent"},{"symbol",1}}
    })}};
    auto filtered=rows(query("control",{{"slot",0},{"temp",0}}));
    require(filtered.size()==1&&filtered[0].at("recordIndex")==0,"malformed or legacy temp matched");
    require(rows(query("control",{{"temp",7}})).empty(),"destination temp matched");
    require(rows(query("control",{{"temp",4294967295u}})).empty(),"sentinel matched");
    require(count(query("absent",J::object())).at("reason")=="stage-not-reported","absent stage falsely observed");
}
