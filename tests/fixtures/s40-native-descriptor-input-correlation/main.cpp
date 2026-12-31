// SPDX-License-Identifier: Apache-2.0
#include "native_runtime_descriptor_text.hpp"
#include "filesystem.hpp"
using Json=nlohmann::json;
// Only the actual selected scalar path/count/identity operations, not
// a substitute for the full typed/dependency obligation validator.
static bool matches(const Json& t,const Json& d,const Json& r,const cx::fs::path& source,
                    const cx::fs::path& object,const std::string& header){
    try {
        if(!cx::native_runtime_descriptor_text_is(t.at("source"),source.generic_string())||
           !cx::native_runtime_descriptor_text_is(d.at("source"),source.generic_string())||
           !cx::native_runtime_descriptor_text_is(d.at("object"),object.generic_string()))return false;
        unsigned role_inputs=0,source_inputs=0;
        const auto& inputs=d.at("inputs");
        if(!inputs.is_array()||inputs.size()!=d.at("inputIdentities")||inputs.size()!=2)return false;
        for(const auto& item:inputs){
            if(cx::native_runtime_descriptor_text_is(item.at("path"),header)&&
               item.at("device")==r.at("roleDevice")&&item.at("inode")==r.at("roleInode"))++role_inputs;
            if(cx::native_runtime_descriptor_text_is(item.at("path"),source.generic_string()))++source_inputs;
        }
        return role_inputs==1&&source_inputs==1;
    }catch(const Json::exception&){return false;}
}
static Json input(const std::string& path,unsigned long device,unsigned long inode){
    Json item=Json::object();item["path"]=Json(path);item["device"]=Json(device);item["inode"]=Json(inode);return item;
}
static void pair_inputs(Json& d,const Json& role,const Json& source){
    d["inputs"]=Json::array({role,source});
}
int main(){
    const cx::fs::path source("/project/src/main.cpp"),object("/out/main.o");
    const char role_bytes[]={'r','o','l','e',char(),static_cast<char>(0x80),'h'};
    const std::string header(role_bytes,sizeof(role_bytes)),shortened(role_bytes,4);
    const auto* header_owner=header.data();
    Json t=Json::object(),d=Json::object(),r=Json::object();
    t["source"]=Json(source.generic_string());d["source"]=Json(source.generic_string());
    d["object"]=Json(object.generic_string());d["inputIdentities"]=Json(2ul);
    r["roleDevice"]=Json(18446744073709551557ul);r["roleInode"]=Json(9223372036854775811ul);
    const Json role=input(header,18446744073709551557ul,9223372036854775811ul);
    const Json src=input(source.generic_string(),4ul,7ul);
    pair_inputs(d,role,src);
    if(!matches(t,d,r,source,object,header))return 1;
    unsigned rejected=0;
    // Individually wrong path text and wrong JSON kinds in all three
    // report fields; restore before the next distinct check.
    t["source"]=Json(object.generic_string());
    if(matches(t,d,r,source,object,header))return 2;
    ++rejected;
    t["source"]=Json(true);
    if(matches(t,d,r,source,object,header))return 3;
    ++rejected;t["source"]=Json(source.generic_string());
    d["source"]=Json(object.generic_string());
    if(matches(t,d,r,source,object,header))return 4;
    ++rejected;
    d["source"]=Json(nullptr);
    if(matches(t,d,r,source,object,header))return 5;
    ++rejected;d["source"]=Json(source.generic_string());
    d["object"]=Json(source.generic_string());
    if(matches(t,d,r,source,object,header))return 6;
    ++rejected;
    d["object"]=Json::array();
    if(matches(t,d,r,source,object,header))return 7;
    ++rejected;d["object"]=Json(object.generic_string());
    // Role/source path text, exact unsigned identity and duplicate inputs.
    if(matches(t,d,r,source,object,shortened))return 8;
    ++rejected;
    pair_inputs(d,role,input(object.generic_string(),4ul,7ul));
    if(matches(t,d,r,source,object,header))return 9;
    ++rejected;
    pair_inputs(d,input(header,18446744073709551556ul,9223372036854775811ul),src);
    if(matches(t,d,r,source,object,header))return 10;
    ++rejected;
    pair_inputs(d,input(header,18446744073709551557ul,9223372036854775812ul),src);
    if(matches(t,d,r,source,object,header))return 11;
    ++rejected;
    pair_inputs(d,role,role);
    if(matches(t,d,r,source,object,header))return 12;
    ++rejected;
    pair_inputs(d,src,src);
    if(matches(t,d,r,source,object,header))return 13;
    ++rejected;
    Json wrong=role;wrong["path"]=Json(17);
    pair_inputs(d,wrong,src);
    if(matches(t,d,r,source,object,header))return 14;
    ++rejected;
    wrong=src;wrong["path"]=Json::object();
    pair_inputs(d,role,wrong);
    if(matches(t,d,r,source,object,header))return 15;
    ++rejected;
    const Json missing=Json::object();
    pair_inputs(d,missing,src);
    if(matches(t,d,r,source,object,header))return 16;
    ++rejected;
    pair_inputs(d,role,missing);
    if(matches(t,d,r,source,object,header))return 17;
    ++rejected;
    pair_inputs(d,role,src);
    if(matches(missing,d,r,source,object,header)||matches(t,missing,r,source,object,header))return 18;
    rejected+=2;
    // Mismatched reported input count and missing role identity.
    d["inputIdentities"]=Json(3ul);
    if(matches(t,d,r,source,object,header))return 19;
    ++rejected;d["inputIdentities"]=Json(2ul);
    if(matches(t,d,missing,source,object,header))return 20;
    ++rejected;
    if(rejected!=20||!matches(t,d,r,source,object,header)||header.data()!=header_owner||
       header.size()!=sizeof(role_bytes))return 21;
    const auto& stored=role.at("path").get_ref<const std::string&>();
    for(unsigned i=0;i<sizeof(role_bytes);++i)
        if(stored[i]!=role_bytes[i]||header[i]!=role_bytes[i])return 22;
    return 42;
}
