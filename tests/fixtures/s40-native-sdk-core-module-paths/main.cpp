// SPDX-License-Identifier: Apache-2.0
#include "native_sdk_module_paths.hpp"
using Json=nlohmann::json;
using Path=cx::fs::path;
static bool checked(const Json& module,const Path& base){
    try{return cx::native_sdk_core_module_paths_match(module,base);}
    catch(const Json::exception&){return false;}
}
int main(){
    const Path prefix("/sdk/prefix");
    const auto base=prefix/"sysroot/usr/lib/cxc/modules";
    const std::string expected[]={(base/"cx.core.bmi").generic_string(),(base/"cx.core.obj").generic_string()};
    if(expected[0]!="/sdk/prefix/sysroot/usr/lib/cxc/modules/cx.core.bmi"||
       expected[1]!="/sdk/prefix/sysroot/usr/lib/cxc/modules/cx.core.obj")return 1;
    const std::string fields[]={"bmi","obj"};
    const char* owners[]={expected[0].data(),expected[1].data()};
    const Json original[]={Json(expected[0]),Json(expected[1])};
    const Json other_module[]={Json((base/"cx.sdk.bmi").generic_string()),Json((base/"cx.sdk.obj").generic_string())};
    Json module=Json::object();
    module["bmi"]=original[0];module["obj"]=original[1];
    const char* stored[]={module.at("bmi").get_ref<const std::string&>().data(),
        module.at("obj").get_ref<const std::string&>().data()};
    if(!checked(module,base))return 2;
    unsigned rejected=0;
    const Json wrong[]={Json(nullptr),Json(true),Json(17),Json::array(),Json::object()};
    for(unsigned field=0;field<2;++field){
        Json altered=module;
        altered[fields[field]]=other_module[field];
        if(checked(altered,base))return 3;
        ++rejected;
        std::string counted=expected[field];counted.push_back(char());counted.push_back('x');
        altered[fields[field]]=Json(counted);
        if(checked(altered,base)||altered.at(fields[field]).get_ref<const std::string&>().size()!=counted.size())return 4;
        ++rejected;
        counted=expected[field];counted.push_back(static_cast<char>(0x80));
        altered[fields[field]]=Json(counted);
        if(checked(altered,base)||altered.at(fields[field]).get_ref<const std::string&>().back()!=static_cast<char>(0x80))return 5;
        ++rejected;
        for(unsigned kind=0;kind<5;++kind){
            altered[fields[field]]=wrong[kind];
            if(checked(altered,base))return 6;
            ++rejected;
        }
        Json partial=Json::object();partial[fields[1-field]]=original[1-field];
        bool threw=false;
        try{(void)cx::native_sdk_core_module_paths_match(partial,base);}
        catch(const Json::exception&){threw=true;}
        if(!threw||checked(partial,base))return 7;
        ++rejected;
    }
    Json first_wrong=Json::object();first_wrong["bmi"]=other_module[0];
    // No catch: second missing member must not be read after wrong first path.
    if(cx::native_sdk_core_module_paths_match(first_wrong,base))return 8;
    ++rejected;
    if(rejected!=19||!checked(module,base))return 9;
    for(unsigned i=0;i<2;++i)
        if(expected[i].data()!=owners[i]||module.at(fields[i]).get_ref<const std::string&>().data()!=stored[i]||
           module.at(fields[i]).get_ref<const std::string&>()!=expected[i])return 10;
    return 42;
}
