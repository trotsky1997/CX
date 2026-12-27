// SPDX-License-Identifier: Apache-2.0
#include "native_sdk_runtime_paths.hpp"
using Json=nlohmann::json;
using Path=cx::fs::path;
static bool matches(const Json& component,const Path& base,bool network){
    return network?cx::native_sdk_network_paths_match(component,base):cx::native_sdk_system_paths_match(component,base);
}
static bool checked(const Json& component,const Path& base,bool network){
    try{return matches(component,base,network);}
    catch(const Json::exception&){return false;}
}
static bool verify(bool network){
    const Path prefix("/sdk/prefix");
    const auto system=prefix/"sysroot/usr/lib/cxc/system";
    const auto loopback=prefix/"sysroot/usr/lib/cxc/network";
    const auto& base=network?loopback:system;
    const std::string system_values[]={(system/"include/cxc/system.h").generic_string(),
        (system/"include").generic_string(),(system/"libcxrt-system.a").generic_string()};
    const std::string network_values[]={(loopback/"include/cxc/network.h").generic_string(),
        (loopback/"include").generic_string(),(loopback/"libcxrt-loopback.a").generic_string()};
    if(system_values[0]!="/sdk/prefix/sysroot/usr/lib/cxc/system/include/cxc/system.h"||
       system_values[1]!="/sdk/prefix/sysroot/usr/lib/cxc/system/include"||
       system_values[2]!="/sdk/prefix/sysroot/usr/lib/cxc/system/libcxrt-system.a"||
       network_values[0]!="/sdk/prefix/sysroot/usr/lib/cxc/network/include/cxc/network.h"||
       network_values[1]!="/sdk/prefix/sysroot/usr/lib/cxc/network/include"||
       network_values[2]!="/sdk/prefix/sysroot/usr/lib/cxc/network/libcxrt-loopback.a")return false;
    const std::string* expected=network?network_values:system_values;
    const std::string* peer=network?system_values:network_values;
    const std::string fields[]={"header","includePath","archive"};
    const char* owners[]={expected[0].data(),expected[1].data(),expected[2].data()};
    const Json original[]={Json(expected[0]),Json(expected[1]),Json(expected[2])};
    Json component=Json::object();
    for(unsigned i=0;i<3;++i)component[fields[i]]=original[i];
    const char* stored[]={component.at("header").get_ref<const std::string&>().data(),
        component.at("includePath").get_ref<const std::string&>().data(),
        component.at("archive").get_ref<const std::string&>().data()};
    if(!checked(component,base,network))return false;
    unsigned rejected=0;
    const Json wrong[]={Json(nullptr),Json(true),Json(17),Json::array(),Json::object()};
    for(unsigned field=0;field<3;++field){
        Json altered=component;
        altered[fields[field]]=Json(peer[field]);
        if(checked(altered,base,network))return false;
        ++rejected;
        std::string counted=expected[field];counted.push_back(char());counted.push_back('x');
        altered[fields[field]]=Json(counted);
        if(checked(altered,base,network)||altered.at(fields[field]).get_ref<const std::string&>().size()!=counted.size())return false;
        ++rejected;
        counted=expected[field];counted.push_back(static_cast<char>(0x80));
        altered[fields[field]]=Json(counted);
        if(checked(altered,base,network)||altered.at(fields[field]).get_ref<const std::string&>().back()!=static_cast<char>(0x80))return false;
        ++rejected;
        for(unsigned kind=0;kind<5;++kind){
            altered[fields[field]]=wrong[kind];
            if(checked(altered,base,network))return false;
            ++rejected;
        }
        Json partial=Json::object();
        for(unsigned i=0;i<3;++i)if(i!=field)partial[fields[i]]=original[i];
        bool threw=false;
        try{(void)matches(partial,base,network);}
        catch(const Json::exception&){threw=true;}
        if(!threw||checked(partial,base,network))return false;
        ++rejected;
    }
    Json first_wrong=Json::object();first_wrong["header"]=original[1];
    if(matches(first_wrong,base,network))return false;
    ++rejected;
    Json second_wrong=Json::object();second_wrong["header"]=original[0];second_wrong["includePath"]=original[2];
    if(matches(second_wrong,base,network))return false;
    ++rejected;
    if(rejected!=29||!checked(component,base,network))return false;
    for(unsigned i=0;i<3;++i)
        if(expected[i].data()!=owners[i]||component.at(fields[i]).get_ref<const std::string&>().data()!=stored[i]||
           component.at(fields[i]).get_ref<const std::string&>()!=expected[i])return false;
    return true;
}
int main(){return verify(false)&&verify(true)?42:1;}
