// SPDX-License-Identifier: Apache-2.0
#include "native_runtime_descriptor_text.hpp"
#include "filesystem.hpp"
using Json=nlohmann::json;
int main(){
    const cx::fs::path base("/sdk/sysroot/usr/lib/cxc/freestanding-memory");
    const std::string include=(base/"include").generic_string();
    const std::string archive=(base/"libcxrt-memory.a").generic_string();
    if(include!="/sdk/sysroot/usr/lib/cxc/freestanding-memory/include"||
       archive!="/sdk/sysroot/usr/lib/cxc/freestanding-memory/libcxrt-memory.a")return 1;
    const Json good(include),wrong(archive);
    const char* good_data=good.get_ref<const std::string&>().data();
    const char* expected_data=include.data();
    const char bytes[]={'p','a','t','h',char(),static_cast<char>(0x80),'x'};
    const std::string counted(bytes,sizeof(bytes));
    const std::string shortened(bytes,4);
    const Json embedded(counted);
    const char* embedded_data=embedded.get_ref<const std::string&>().data();
    const Json nil(nullptr),boolean(true),numeric(17),object=Json::object(),array=Json::array();
    unsigned accepted=0,rejected=0;
    for(unsigned round=0;round<8;++round){
        if(!cx::native_runtime_descriptor_text_is(good,include)||
           !cx::native_runtime_descriptor_text_is(wrong,archive)||
           !cx::native_runtime_descriptor_text_is(embedded,counted))return 2;
        accepted+=3;
        if(cx::native_runtime_descriptor_text_is(good,archive)||
           cx::native_runtime_descriptor_text_is(wrong,include)||
           cx::native_runtime_descriptor_text_is(embedded,shortened)||
           cx::native_runtime_descriptor_text_is(nil,include)||
           cx::native_runtime_descriptor_text_is(boolean,include)||
           cx::native_runtime_descriptor_text_is(numeric,include)||
           cx::native_runtime_descriptor_text_is(object,include)||
           cx::native_runtime_descriptor_text_is(array,include))return 3;
        rejected+=8;
        if(good.get_ref<const std::string&>().data()!=good_data||
           include.data()!=expected_data||
           embedded.get_ref<const std::string&>().data()!=embedded_data||
           embedded.get_ref<const std::string&>().size()!=sizeof(bytes))return 4;
        for(std::size_t i=0;i<sizeof(bytes);++i)
            if(embedded.get_ref<const std::string&>()[i]!=bytes[i])return 5;
    }
    if(accepted!=24||rejected!=64)return 6;
    Json descriptor=Json::object();
    descriptor["includePath"]=good;
    descriptor["archive"]=wrong;
    // Exact actual descriptor path/archive field shape; expected path
    // temporary remains alive through this synchronous predicate.
    if(!cx::native_runtime_descriptor_text_is(descriptor.at("includePath"),(base/"include").generic_string())||
       !cx::native_runtime_descriptor_text_is(descriptor.at("archive"),(base/"libcxrt-memory.a").generic_string()))return 7;
    bool caught=false;
    try { (void)cx::native_runtime_descriptor_text_is(descriptor.at("path"),include); }
    catch(const Json::exception&) {caught=true;}
    if(!caught)return 8;
    return 42;
}
