// SPDX-License-Identifier: Apache-2.0
#include "native_runtime_descriptor_text.hpp"
#include "filesystem.hpp"
using Json=nlohmann::json;
// Actual four SDK identity path operands, not a whole SDK validator.
static bool report_paths(const Json& report,const cx::fs::path& prefix,
                         const cx::fs::path& driver){
    try {
        if(!cx::native_runtime_descriptor_text_is(report.at("root"),prefix.generic_string())||
           !cx::native_runtime_descriptor_text_is(report.at("driver"),driver.generic_string())||
           !cx::native_runtime_descriptor_text_is(report.at("manifest"),(prefix/"share/cxc/sdk.json").generic_string())||
           !cx::native_runtime_descriptor_text_is(report.at("sysroot"),(prefix/"sysroot").generic_string()))return false;
        return true;
    }catch(const Json::exception&){return false;}
}
int main(){
    const cx::fs::path prefix("/sdk/prefix");
    const auto driver=prefix/"bin/cxc";
    const std::string expected[]={prefix.generic_string(),driver.generic_string(),
        (prefix/"share/cxc/sdk.json").generic_string(),(prefix/"sysroot").generic_string()};
    if(expected[0]!="/sdk/prefix"||expected[1]!="/sdk/prefix/bin/cxc"||
       expected[2]!="/sdk/prefix/share/cxc/sdk.json"||expected[3]!="/sdk/prefix/sysroot")return 1;
    const std::string fields[]={"root","driver","manifest","sysroot"};
    const char* owners[]={expected[0].data(),expected[1].data(),expected[2].data(),expected[3].data()};
    const Json original[]={Json(expected[0]),Json(expected[1]),Json(expected[2]),Json(expected[3])};
    Json report=Json::object();
    for(unsigned i=0;i<4;++i)report[fields[i]]=original[i];
    const char* stored[]={report.at("root").get_ref<const std::string&>().data(),
        report.at("driver").get_ref<const std::string&>().data(),
        report.at("manifest").get_ref<const std::string&>().data(),
        report.at("sysroot").get_ref<const std::string&>().data()};
    if(!report_paths(report,prefix,driver))return 2;
    for(unsigned i=0;i<4;++i)
        if(report.at(fields[i]).get_ref<const std::string&>().data()!=stored[i])return 3;
    unsigned rejected=0;
    const Json wrong[]={Json(nullptr),Json(true),Json(17),Json::array(),Json::object()};
    for(unsigned field=0;field<4;++field){
        report[fields[field]]=original[(field+1)%4];
        if(report_paths(report,prefix,driver))return 4;
        ++rejected;
        std::string counted=expected[field];
        counted.push_back(char());
        counted.push_back('x');
        report[fields[field]]=Json(counted);
        if(report_paths(report,prefix,driver)||report.at(fields[field]).get_ref<const std::string&>().size()!=counted.size())return 5;
        ++rejected;
        counted=expected[field];counted.push_back(static_cast<char>(0x80));
        report[fields[field]]=Json(counted);
        if(report_paths(report,prefix,driver)||report.at(fields[field]).get_ref<const std::string&>().back()!=static_cast<char>(0x80))return 6;
        ++rejected;
        for(unsigned kind=0;kind<5;++kind){
            report[fields[field]]=wrong[kind];
            if(report_paths(report,prefix,driver))return 7;
            ++rejected;
        }
        report[fields[field]]=original[field];
        Json partial=Json::object();
        for(unsigned i=0;i<4;++i)if(i!=field)partial[fields[i]]=original[i];
        if(report_paths(partial,prefix,driver))return 8;
        ++rejected;
    }
    if(rejected!=36||!report_paths(report,prefix,driver))return 9;
    for(unsigned i=0;i<4;++i){
        if(expected[i].data()!=owners[i]||report.at(fields[i]).get_ref<const std::string&>()!=expected[i])return 10;
    }
    return 42;
}
