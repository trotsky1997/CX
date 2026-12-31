// SPDX-License-Identifier: Apache-2.0
#include "native_runtime_descriptor_text.hpp"
#include "filesystem.hpp"
#include <optional>
#include <cstdint>
using Json=nlohmann::json;
// The actual selected declaration/direct-call row criteria; this
// independent unit builds JSON fixtures, not compiler evidence.
static bool row_paths_match(const Json& t,const cx::fs::path& source,const std::string& header){
    try {
        for(const auto* name:{"malloc","free"}){
            std::optional<uint64_t> entity;
            for(const auto& e:t.at("entities"))
                if(e.at("name")==name){
                    if(entity||e.at("kind")!="function"||e.at("defined")!=false||e.at("imported")!=false||
                       !e.at("id").is_number_unsigned())return false;
                    entity=e.at("id").get<uint64_t>();
                }
            if(!entity)return false;
            unsigned declarations=0,calls=0;
            for(const auto& row:t.at("declarations"))if(row.at("entityId")==*entity){
                if(!cx::native_runtime_descriptor_text_is(row.at("file"),header))return false;
                ++declarations;
            }
            for(const auto& row:t.at("expressions"))if(row.value("directCall",false)&&row.at("entityId")==*entity){
                if(!cx::native_runtime_descriptor_text_is(row.at("file"),source.generic_string()))return false;
                ++calls;
            }
            if(declarations!=1||calls!=1)return false;
        }
        return true;
    }catch(const Json::exception&){return false;}
}
static Json entity_row(const char* name,uint64_t id){
    Json e=Json::object();e["name"]=Json(name);e["kind"]=Json("function");
    e["defined"]=Json(false);e["imported"]=Json(false);e["id"]=Json(id);return e;
}
static Json declaration_row(uint64_t id,const Json& file){
    Json e=Json::object();e["entityId"]=Json(id);e["file"]=file;return e;
}
static Json expression_row(uint64_t id,const Json& file,bool direct){
    Json e=declaration_row(id,file);e["directCall"]=Json(direct);return e;
}
int main(){
    const cx::fs::path source("/project/src/main.cpp");
    const char bytes[]={'r','o','l','e',char(),static_cast<char>(0x80),'h'};
    const std::string header(bytes,sizeof(bytes)),shortened(bytes,4);
    const char* owner=header.data();
    const uint64_t malloc_id=18446744073709551557ul,free_id=9223372036854775811ul,other_id=17ul;
    const Json me=entity_row("malloc",malloc_id),fe=entity_row("free",free_id),oe=entity_row("other",other_id);
    const Json md=declaration_row(malloc_id,Json(header)),fd=declaration_row(free_id,Json(header));
    const Json mc=expression_row(malloc_id,Json(source.generic_string()),true);
    const Json fc=expression_row(free_id,Json(source.generic_string()),true);
    // Non-direct and unrelated rows must not contribute a match, even
    // when their file is missing or has an unrelated value.
    Json nondirect=Json::object();nondirect["entityId"]=Json(malloc_id);nondirect["directCall"]=Json(false);
    Json unrelated=Json::object();unrelated["entityId"]=Json(other_id);unrelated["directCall"]=Json(true);
    const Json entities=Json::array({me,fe,oe});
    const Json declarations=Json::array({md,fd,unrelated});
    const Json expressions=Json::array({mc,fc,nondirect,unrelated});
    Json t=Json::object();t["entities"]=entities;t["declarations"]=declarations;t["expressions"]=expressions;
    if(!row_paths_match(t,source,header))return 1;
    unsigned rejected=0;
    t["declarations"]=Json::array({declaration_row(malloc_id,Json(shortened)),fd});
    if(row_paths_match(t,source,header))return 2;
    ++rejected;
    t["declarations"]=Json::array({md,declaration_row(free_id,Json(false))});
    if(row_paths_match(t,source,header))return 3;
    ++rejected;
    Json missing=Json::object();missing["entityId"]=Json(malloc_id);
    t["declarations"]=Json::array({missing,fd});
    if(row_paths_match(t,source,header))return 4;
    ++rejected;
    t["declarations"]=Json::array({md,md,fd});
    if(row_paths_match(t,source,header))return 5;
    ++rejected;
    t["declarations"]=Json::array({fd});
    if(row_paths_match(t,source,header))return 6;
    ++rejected;t["declarations"]=declarations;
    t["expressions"]=Json::array({expression_row(malloc_id,Json("/elsewhere.cpp"),true),fc});
    if(row_paths_match(t,source,header))return 7;
    ++rejected;
    t["expressions"]=Json::array({mc,expression_row(free_id,Json(nullptr),true)});
    if(row_paths_match(t,source,header))return 8;
    ++rejected;
    missing["directCall"]=Json(true);
    t["expressions"]=Json::array({missing,fc});
    if(row_paths_match(t,source,header))return 9;
    ++rejected;
    t["expressions"]=Json::array({mc,mc,fc});
    if(row_paths_match(t,source,header))return 10;
    ++rejected;
    t["expressions"]=Json::array({fc});
    if(row_paths_match(t,source,header))return 11;
    ++rejected;
    t["expressions"]=Json::array({nondirect,fc});
    if(row_paths_match(t,source,header))return 12;
    ++rejected;
    t["expressions"]=Json::array({expression_row(malloc_id-1,Json(source.generic_string()),true),fc});
    if(row_paths_match(t,source,header))return 13;
    ++rejected;t["expressions"]=expressions;
    t["entities"]=Json::array({me,me,fe});
    if(row_paths_match(t,source,header))return 14;
    ++rejected;
    t["entities"]=Json::array({fe,oe});
    if(row_paths_match(t,source,header))return 15;
    ++rejected;t["entities"]=entities;
    if(rejected!=14||!row_paths_match(t,source,header)||header.data()!=owner||header.size()!=sizeof(bytes))return 16;
    const auto& stored=md.at("file").get_ref<const std::string&>();
    for(unsigned i=0;i<sizeof(bytes);++i)if(stored[i]!=bytes[i]||header[i]!=bytes[i])return 17;
    return 42;
}
