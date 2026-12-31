// SPDX-License-Identifier: Apache-2.0
#pragma once
#include "cx.hpp"
#include "native_runtime_descriptor_text.hpp"
#include "native_runtime_components.hpp"
#include "native_runtime_component_contract.hpp"
#include <iterator>

namespace cx {
inline bool native_runtime_obligation_capability(const Json& sdk) {
    try {return sdk.at("backend")=="native"&&sdk.at("profile")=="native-freestanding-runtime"&&
        native_runtime_descriptor_list_is(sdk.at("selectedComponents"),native_selected_runtime_components())&&
        sdk.at("capabilities").at("nativeRuntimeObligationScope")==native_runtime_obligation_scope;}
    catch(const Json::exception&){return false;}
}
inline bool native_runtime_obligation_requested(const Plan& plan) {
    for(const auto& [id,node]:plan.nodes) {
        const auto n=node.cfg.value("native",Json::object());
        if(n.contains("runtimeObligations")||n.value("sdkComponent",string{})=="freestanding-runtime")return true;
    }
    return false;
}
inline bool native_runtime_component_discovery(const Json& sdk,const Path& prefix) {
    try {
        if(!native_runtime_obligation_capability(sdk)||!native_runtime_descriptor_list_is(sdk.at("installedComponents"),native_selected_runtime_components()))return false;
        const auto& components=sdk.at("components");const auto& work=sdk.at("work");
        if(!components.is_object()||components.size()!=7+std::size(native_scoped_runtime_components))return false;
        const auto count=[](const Json& n,uint64_t low,uint64_t high){
            return n.is_number_unsigned()&&n.get<uint64_t>()>=low&&n.get<uint64_t>()<=high;};
        for(const auto& row:native_scoped_runtime_components) {
            const auto base=prefix/"sysroot/usr/lib/cxc"/row.name;const auto& c=components.at(row.name);
            const string work_prefix=row.work;
            if(c.at("available")!=true||c.at("kind")!=row.kind||
               (row.scope&&c.at("scope")!=row.scope)||
               !native_runtime_descriptor_text_is(c.at(string(row.kind)=="directory"?"path":"includePath"),(base/"include").generic_string())||
               !count(c.at("headerFiles"),1,256)||!count(c.at("headerExtentBytes"),1,16ull<<20)||
               work.at(work_prefix+"HeaderFiles")!=c.at("headerFiles")||
               !work.at(work_prefix+"HeaderBytes").is_number_unsigned()||work.at(work_prefix+"HeaderBytes")!=0)
                return false;
            if(row.archive) {
                if(!native_runtime_descriptor_text_is(c.at("archive"),(base/row.archive).generic_string())||
                   !count(c.at("archiveBytes"),1,16ull<<20)||
                   !count(c.at("archiveMembers"),row.members,row.members)||
                   work.at(work_prefix+"ArchiveBytes")!=c.at("archiveBytes")||
                   work.at(work_prefix+"ArchiveMembers")!=c.at("archiveMembers"))return false;
            }
        }
        return true;
    }catch(const Json::exception&){return false;}
}
// Ordinary typed and dependency facts are correlated, not upgraded.
// Only a fresh matching selected linker transaction can discharge
// the pending obligation.
inline std::optional<Json> read_runtime_obligation_json(const Path& p) {
    if(fs::is_symlink(p)||!fs::is_regular_file(p)||!fs::file_size(p)||fs::file_size(p)>1024*1024)return {};
    bool duplicate=false;std::vector<std::set<string>> members;
    auto callback=[&](int,Json::parse_event_t event,Json& value) {
        if(event==Json::parse_event_t::object_start)members.push_back(std::set<std::string>{});
        if(event==Json::parse_event_t::key&&!members.back().insert(value.get<string>()).second)duplicate=true;
        if(event==Json::parse_event_t::object_end)members.pop_back();
        return true;
    };
    auto data=Json::parse(read(p),callback,false);
    if(duplicate||!data.is_object())return {};
    return data;
}
inline bool native_provisional_compile(const Json& r,const Json& t,const Json& d,
    const Path& source,const Path& object,int edition,uint64_t bytes,const Json& sdk)
{
    try {
        if(!native_runtime_obligation_capability(sdk))return false;
        const auto& c=sdk.at("components").at("freestanding-cstdlib");
        const auto header=(path(c.at("includePath").get<string>())/"cx/native_allocation_api.hpp").generic_string();
        if(r.at("schema")!="cxc.native-runtime-obligations.v1"||r.at("scope")!=native_runtime_obligation_scope||
           r.at("provisional")!=true||r.at("accepted")!=false||r.at("compileProofComplete")!=true||
           !native_runtime_descriptor_text_is(r.at("source"),source.generic_string())||
           !native_runtime_descriptor_text_is(r.at("object"),object.generic_string())||
           r.at("objectBytes")!=bytes||r.at("cxxEdition")!=edition||
           !native_runtime_descriptor_text_is(r.at("roleHeader"),header)||
           r.at("selectedArchive")!=c.at("archive")||r.at("providerMember")!="alloc.obj"||
           !r.at("roleDevice").is_number_unsigned()||!r.at("roleInode").is_number_unsigned()||
           r.at("roleInode")==0||bytes==0)return false;
        for(const char* k:{"validatedLowIR","validatedABI","validatedMachine","validatedObject"})if(r.at(k)!=true)return false;
        for(const char* k:{"sourceFunctions","initializedFunctions","machineFunctions"})
            if(!r.at(k).is_number_unsigned()||r.at(k)==0)return false;
        if(r.at("sourceFunctions")!=r.at("initializedFunctions")||r.at("sourceFunctions")!=r.at("machineFunctions"))return false;
        const auto& all=r.at("obligations");
        if(!all.is_array()||all.size()!=1)return false;
        const auto& o=all.at(0);
        if(o.at("kind")!="allocation-lifecycle"||!o.at("function").is_string()||o.at("function")==""||
           !o.at("section").is_string()||o.at("section")==""||
           o.at("size")!=47||o.at("allocationField")!=15||o.at("releaseField")!=35||
           o.at("privateCells")!=1||o.at("loads")!=2||o.at("stores")!=1||o.at("uses")!=5||o.at("exitPaths")!=2)
            return false;
        for(const char* k:{"extent","offset","lowirCorrelation","binding","visibility","work"})
            if(!o.at(k).is_number_unsigned())return false;
        if(o.at("extent")==0||o.at("extent")>64||o.at("offset").get<uint64_t>()>bytes||
           o.at("work")==0)return false;
        if(t.at("schema")!="cxc.native-typed-facts.v1"||t.at("scope")!="native-typed-facts-v1"||
           t.at("accepted")!=true||t.at("frontend")!="CXCfronted"||t.at("target")!="linux-x64"||
           !native_runtime_descriptor_text_is(t.at("source"),source.generic_string())||t.at("cxxEdition")!=edition||
           t.at("safety")!="ordinary-native"||t.at("lowering").at("functions")!=r.at("sourceFunctions")||
           !t.at("imports").empty())return false;
        if(d.at("schema")!="cxc.native-tu-dependencies.v1"||d.at("scope")!="native-tu-dependencies-v1"||
           d.at("accepted")!=true||d.at("complete")!=true||d.at("target")!="linux-x64"||
           !native_runtime_descriptor_text_is(d.at("source"),source.generic_string())||!native_runtime_descriptor_text_is(d.at("object"),object.generic_string())||
           d.at("objectBytes")!=bytes||d.at("cxxEdition")!=edition||d.at("safety")!="ordinary-native"||
           d.at("volatileTime")!=false||d.at("resourceEmbed")!=false)return false;
        unsigned role_inputs=0,source_inputs=0;
        const auto& inputs=d.at("inputs");
        if(!inputs.is_array()||inputs.size()!=d.at("inputIdentities")||inputs.size()!=2)return false;
        for(const auto& item:inputs) {
            if(native_runtime_descriptor_text_is(item.at("path"),header)&&item.at("device")==r.at("roleDevice")&&item.at("inode")==r.at("roleInode"))++role_inputs;
            if(native_runtime_descriptor_text_is(item.at("path"),source.generic_string()))++source_inputs;
        }
        if(role_inputs!=1||source_inputs!=1||!native_runtime_descriptor_list_is(t.at("dependencies"),Strings{header}))return false;
        for(const auto* name:{"malloc","free"}) {
            std::optional<uint64_t> entity;
            for(const auto& e:t.at("entities"))
                if(e.at("name")==name) {
                    if(entity||e.at("kind")!="function"||e.at("defined")!=false||e.at("imported")!=false||
                       !e.at("id").is_number_unsigned())return false;
                    entity=e.at("id").get<uint64_t>();
                }
            if(!entity)return false;
            unsigned declarations=0,calls=0;
            for(const auto& row:t.at("declarations"))if(row.at("entityId")==*entity) {
                if(!native_runtime_descriptor_text_is(row.at("file"),header))return false;
                ++declarations;
            }
            for(const auto& row:t.at("expressions"))if(row.value("directCall",false)&&row.at("entityId")==*entity) {
                if(!native_runtime_descriptor_text_is(row.at("file"),source.generic_string()))return false;
                ++calls;
            }
            if(declarations!=1||calls!=1)return false;
        }
        return true;
    }catch(const Json::exception&){return false;}
}
}
