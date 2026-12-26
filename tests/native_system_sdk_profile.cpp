// SPDX-License-Identifier: Apache-2.0
#include "../src/native_sdk_discovery.hpp"
#include "../src/native_link_profile.hpp"
#include <cassert>
#include <fstream>
int main(int argc,char** argv) {
    using namespace cx;
    assert(argc==4);
    const auto read=[](const char* name){std::ifstream in(name,std::ios::binary);assert(in);return string(std::istreambuf_iterator<char>(in),{});};
    const auto actual_default=Json::parse(read(argv[1])), actual_selected=Json::parse(read(argv[2])), link=Json::parse(read(argv[3]));
    const Path prefix=path(actual_selected.at("root").get<string>()),driver=path(actual_selected.at("driver").get<string>());
    const auto version=actual_selected.at("version").get<string>();
    assert(native_sdk_prefix(driver)==prefix);
    const Strings base{"core"},selected{"core","system"};
    auto admit=[&](const Json& v){return native_sdk_report(v.dump(),prefix,driver,version,selected);};
    auto base_admit=[&](const Json& v){return native_sdk_report(v.dump(),prefix,driver,version,base);};
    assert(native_sdk_components({"system"})==selected);assert(base_admit(actual_default));assert(admit(actual_selected));
    assert(!admit(actual_default)&&!base_admit(actual_selected));
    for(auto names:std::vector<Strings>{{"system","system"},{"system","core-headers"},{"system","core-module"},{"system","modules"}}){
        try{(void)native_sdk_components(names);assert(false);}catch(const internal::Failure& e){assert(e.code=="sdk");}
    }
    Strings flags;native_sdk_append_system(flags,actual_selected);assert(flags==Strings{"--sdk-component=system"});
    auto v=actual_default;v["work"]["systemHeaderFiles"]=1u;assert(!base_admit(v));
    v=actual_default;v["work"]["systemArchiveBytes"]=1u;assert(!base_admit(v));
    v=actual_selected;v["capabilities"].erase("systemFoundationScope");assert(!admit(v));
    v=actual_selected;v["components"]["system"]["header"]="/usr/include/cxc/system.h";assert(!admit(v));
    v=actual_selected;v["components"]["system"]["includePath"]="/usr/include";assert(!admit(v));
    v=actual_selected;v["components"]["system"]["archive"]="/usr/lib/libc.a";assert(!admit(v));
    v=actual_selected;v["components"]["system"]["headerExtentBytes"]=0u;assert(!admit(v));
    v=actual_selected;v["components"]["system"]["archiveMembers"]=2u;assert(!admit(v));
    v=actual_selected;v["work"]["systemArchiveBytes"]=0u;assert(!admit(v));
    v=actual_selected;v["work"]["systemHeaderBytes"]=1u;assert(!admit(v));
    const auto size=link.at("proof").at("executableBytes").get<std::uint64_t>();
    auto link_admit=[&](const Json& x){return native_link_report(x.dump(),size,actual_selected);};
    assert(link_admit(link));assert(!native_link_report(link.dump(),size,actual_default));
    v=link;v["proof"]["sdkSystemArchive"]="/usr/lib/libc.a";assert(!link_admit(v));
    v=link;v["proof"]["sdkSystemMembersDecoded"]=2u;assert(!link_admit(v));
    v=link;v["proof"]["sdkSystemMembersSelected"]=2u;assert(!link_admit(v));
    v=link;v["proof"].erase("sdkSystemMembersSelected");assert(!link_admit(v));
}
