// SPDX-License-Identifier: Apache-2.0
#include "../src/cps_installed_component_query.hpp"
#include <cx/session.hpp>
#include <cx/json_file.hpp>
#include <fstream>
#include <iostream>
#include <cstdlib>
#include <stdexcept>

template<class T> concept StreamRead=requires(std::istream& in,T& value){in>>value;};
template<class T> concept StreamWrite=requires(std::ostream& out,const T& value){out<<value;};
static_assert(!StreamRead<cx::Json> && !StreamWrite<cx::Json>);
static void put(const cx::Path& path,const std::string& bytes) {
    std::ofstream f(path,std::ios::binary);f.write(bytes.data(),bytes.size());f.close();if(!f)throw std::runtime_error("test write");
}
int main(int argc,char** argv){
    using namespace cx;
    if(argc!=2)return 1;const Path root=fs::absolute(argv[1]);fs::create_directories(root/"session");
    const auto manifest=root/"manifest.json";
    const auto good=Json{{"package","Example"},{"files",Json::array()}}.dump();
    put(manifest,good);auto result=cps::installed_component_query(root,"manifest.json");
    if(!result||result->at("package")!="Example")return 2;
    put(manifest,good+" {}");result=cps::installed_component_query(root,"manifest.json");
    if(result||result.error().code!="invalid-install-manifest")return 3;
    put(manifest,"{");result=cps::installed_component_query(root,"manifest.json");
    if(result||result.error().code!="invalid-install-manifest")return 4;
    fs::remove(manifest);result=cps::installed_component_query(root,"manifest.json");
    if(result||result.error().code!="manifest-read-failed")return 5;
    {std::ofstream f(manifest,std::ios::binary);f.seekp(16u*1024u*1024u);f.put('x');}
    result=cps::installed_component_query(root,"manifest.json");
    if(result||result.error().code!="manifest-read-failed")return 6;
#ifdef _WIN32
    if(::_wputenv_s(L"CX_DEV_DIR",(root/"session").c_str()))return 7;
#else
    if(::setenv("CX_DEV_DIR",(root/"session").c_str(),1))return 7;
#endif
    const auto session=root/"session";const auto input=session/"input.json";
    const std::string prior=Json{{"schema","cx-state/1"},{"format","test"},{"version",1},{"payload",{{"answer",42}}}}.dump();
    put(input,prior);dev_session initial("test",1);
    if(!initial.has_previous()||initial.previous().at("answer")!=42)return 8;
    initial.publish(Json{{"answer",43}});
    std::string published;JsonBytesWork work;
    if(read_json_file_bytes(session/"state.json",4u*1024u*1024u,published,work)!=JsonBytesStatus::ok||Json::parse(published).at("payload").at("answer")!=43)return 9;
    for(const auto& bad:{prior+" {}",std::string("{"),std::string(4u*1024u*1024u+1,'x')}) {
        put(input,bad);bool rejected=false;try{dev_session next("test",1);}catch(const std::exception&){rejected=true;}
        if(!rejected)return 10;
        std::string unchanged;if(read_json_file_bytes(session/"state.json",4u*1024u*1024u,unchanged,work)!=JsonBytesStatus::ok||unchanged!=published)return 11;
    }
    put(input,prior);dev_session recovered("test",1);
    if(recovered.previous().at("answer")!=42)return 12;
    std::cout<<"JSON_PROFILE_PRODUCTION_PASS cps=5 session=5 no_stream=2\n";return 42;
}
