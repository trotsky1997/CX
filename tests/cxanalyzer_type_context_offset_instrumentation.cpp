// SPDX-License-Identifier: Apache-2.0
#include <cx/analyzer/type_context_query.hpp>
#include <fstream>
#include <iostream>
#include <sstream>
#include <stdexcept>
using namespace cx::analyzer;
using Json=nlohmann::json;
static void require(bool ok,const char* why){if(!ok)throw std::runtime_error(why);}
static std::string bytes(const char* path){std::ifstream in(path,std::ios::binary);require(bool(in),"fixture unavailable");std::ostringstream out;out<<in.rdbuf();return out.str();}
int main(int argc,char** argv){
    require(argc==4,"actual CXC report, primary, header");
    const Json report=Json::parse(bytes(argv[1]));
    require(report.at("format")=="cxc.editor-facts.v1","actual producer format");
    for(const auto& [file,name]:std::vector<std::pair<std::string,std::string>>{{argv[2],"primary_value"},{argv[3],"header_value"}}){
        const auto text=bytes(file.c_str());const auto start=text.find(name);require(start!=std::string::npos,"known lexical fixture anchor");
        Json raw;
        for(const auto& observation:report.at("observations")){
            if(observation.value("kind",std::string{})!="declaration"||observation.value("extent",std::string{})!="byte-range")continue;
            const auto& r=observation.at("range");
            if(r.at("file")==file&&r.at("beginByte")==start&&r.at("endByte")==start+name.size())raw=observation;
        }
        require(!raw.is_null(),"native exact physical declaration range");
        const auto type=raw.at("declared");require(type.is_number_integer(),"actual raw declared ID");
        const auto exact=type_context_query(report,{{"source",file},{"beginByte",start},{"endByte",start+name.size()},{"typeId",type}});
        require(exact.at("observations").size()==1&&exact.at("observations")[0].at("observation")==raw,"exact real row");
        for(std::size_t at:{start,start+1,start+name.size()-1,start+name.size()}){
            const Json request={{"source",file},{"byteOffset",at},{"typeId",type}};
            const auto actual=type_context_query(report,request);
            if(at<start+name.size())require(actual.at("observations")==exact.at("observations"),"interior actual half-open match");
            else require(actual.at("observations").empty(),"exclusive physical end");
            std::cout<<Json{{"source",file},{"nativeObservation",raw},{"request",request},{"response",actual}}.dump()<<'\n';
        }
        const Json wrong={{"source",file+".different"},{"byteOffset",start+1},{"typeId",type}};
        const auto absent=type_context_query(report,wrong);require(absent.at("observations").empty(),"foreign physical file omitted");
        std::cout<<Json{{"source",file},{"request",wrong},{"response",absent}}.dump()<<'\n';
    }
}
