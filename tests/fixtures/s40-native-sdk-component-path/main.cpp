// SPDX-License-Identifier: Apache-2.0
#include "native_sdk_component_available.hpp"
using Json=nlohmann::json;
using Path=cx::fs::path;
static bool checked_row(const Json& row,const char* kind,const Path& path){
    try{return cx::native_sdk_component_available(row,kind,path);}
    catch(const Json::exception&){return false;}
}
int main(){
    const Path prefix("/sdk/prefix");
    const auto driver=prefix/"bin/cxc";
    const Path paths[]={driver,driver,driver,driver,prefix/"sysroot",
        prefix/"sysroot/usr/include",prefix/"sysroot/usr/lib/libcxrt-minimal.a"};
    const char* kinds[]={"file","in-process","in-process","in-process","directory","directory","archive"};
    const std::string names[]={"driver","frontend","linker","runtime","sysroot","headers","libraries"};
    const char* texts[]={"/sdk/prefix/bin/cxc","/sdk/prefix/bin/cxc","/sdk/prefix/bin/cxc","/sdk/prefix/bin/cxc",
        "/sdk/prefix/sysroot","/sdk/prefix/sysroot/usr/include","/sdk/prefix/sysroot/usr/lib/libcxrt-minimal.a"};
    const std::string fields[]={"available","kind","path"};
    const Json wrong[]={Json(nullptr),Json(true),Json(17),Json::array(),Json::object()};
    Json components=Json::object();
    std::string expected[7];
    const char* owners[7]={};
    for(unsigned i=0;i<7;++i){
        expected[i]=paths[i].generic_string();
        if(expected[i]!=texts[i])return 1;
        owners[i]=expected[i].data();
        Json row=Json::object();row["available"]=true;row["kind"]=kinds[i];row["path"]=expected[i];
        components[names[i]]=row;
    }
    unsigned accepted=0,rejected=0;
    for(unsigned i=0;i<7;++i){
        const auto& row=components.at(names[i]);
        const char* stored=row.at("path").get_ref<const std::string&>().data();
        if(!checked_row(row,kinds[i],paths[i]))return 2;
        ++accepted;
        Json altered=row;altered["available"]=false;
        if(checked_row(altered,kinds[i],paths[i]))return 3;
        ++rejected;
        altered=row;altered["kind"]="wrong-kind";
        if(checked_row(altered,kinds[i],paths[i]))return 4;
        ++rejected;
        altered=row;altered["path"]="/sdk/wrong";
        if(checked_row(altered,kinds[i],paths[i]))return 5;
        ++rejected;
        std::string counted=expected[i];counted.push_back(char());counted.push_back('x');
        altered["path"]=counted;
        if(checked_row(altered,kinds[i],paths[i])||altered.at("path").get_ref<const std::string&>().size()!=counted.size())return 6;
        ++rejected;
        counted=expected[i];counted.push_back(static_cast<char>(0x80));
        altered["path"]=counted;
        if(checked_row(altered,kinds[i],paths[i])||altered.at("path").get_ref<const std::string&>().back()!=static_cast<char>(0x80))return 7;
        ++rejected;
        for(unsigned k=0;k<5;++k){
            altered["path"]=wrong[k];
            if(checked_row(altered,kinds[i],paths[i]))return 8;
            ++rejected;
        }
        for(unsigned missing=0;missing<3;++missing){
            Json partial=Json::object();
            for(unsigned f=0;f<3;++f)if(f!=missing)partial[fields[f]]=row.at(fields[f]);
            bool threw=false;
            try{(void)cx::native_sdk_component_available(partial,kinds[i],paths[i]);}
            catch(const Json::exception&){threw=true;}
            if(!threw||checked_row(partial,kinds[i],paths[i]))return 9;
            ++rejected;
        }
        Json unavailable=Json::object();unavailable["available"]=false;
        // Direct call without catch: later missing fields must not be read.
        if(cx::native_sdk_component_available(unavailable,kinds[i],paths[i]))return 10;
        ++rejected;
        Json wrong_kind=Json::object();wrong_kind["available"]=true;wrong_kind["kind"]="wrong-kind";
        if(cx::native_sdk_component_available(wrong_kind,kinds[i],paths[i]))return 11;
        ++rejected;
        if(!checked_row(row,kinds[i],paths[i])||row.at("path").get_ref<const std::string&>().data()!=stored||
           expected[i].data()!=owners[i]||expected[i]!=paths[i].generic_string()||
           row.at("path").get_ref<const std::string&>()!=expected[i])return 12;
        ++accepted;
    }
    if(accepted!=14||rejected!=105||components.size()!=7)return 13;
    return 42;
}
