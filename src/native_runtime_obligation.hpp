// SPDX-License-Identifier: Apache-2.0
#pragma once
#include "cx.hpp"
#include <array>
#include <fstream>
#include <limits>

namespace cx {
inline constexpr const char* native_runtime_obligation_scope="native-selected-runtime-obligations-v1";
inline const Strings& native_selected_runtime_components() {
    static const Strings result={"core","freestanding-errno","freestanding-stdio","freestanding-headers",
        "freestanding-cstdlib","freestanding-output","freestanding-string","freestanding-functional",
        "freestanding-vector","freestanding-platform","freestanding-process","freestanding-memory",
        "freestanding-stdexcept","freestanding-worker","freestanding-system-error","freestanding-fs-paths"};
    return result;
}
struct NativeScopedRuntimeComponent {
    const char* name;const char* kind;const char* scope;
    const char* work;const char* archive;const char* link;
    unsigned members;
};
inline constexpr NativeScopedRuntimeComponent native_scoped_runtime_components[]={
    {"freestanding-errno","native-freestanding-errno-runtime",nullptr,"errno","libcxrt-errno.a","Errno",1},
    {"freestanding-stdio","native-freestanding-stdio-runtime","native-scoped-unbuffered-file-v1","stdio","libcxrt-stdio.a","Stdio",10},
    {"freestanding-headers","directory",nullptr,"freestanding",nullptr,nullptr,0},
    {"freestanding-cstdlib","native-freestanding-cstdlib-runtime","native-bounded-cstdlib-v1","cstdlib","libcxrt-cstdlib.a","Cstdlib",4},
    {"freestanding-output","native-freestanding-output-runtime","native-explicit-file-output-v1","output","libcxrt-output.a","Output",1},
    {"freestanding-string","native-freestanding-char-string-headers","native-owned-char-string-v1","string",nullptr,nullptr,0},
    {"freestanding-functional","native-freestanding-functional-runtime","native-bounded-functional-v1","functional","libcxrt-functional.a","Functional",1},
    {"freestanding-vector","native-freestanding-finite-vector-headers","native-finite-vector-v1","vector",nullptr,nullptr,0},
    {"freestanding-platform","native-freestanding-linux-platform-runtime","native-linux-platform-paths-v1","platform","libcxrt-platform.a","Platform",2},
    {"freestanding-process","native-freestanding-pinned-process-runtime","native-pinned-sibling-process-v1","process","libcxrt-process.a","Process",1},
    {"freestanding-memory","native-freestanding-allocation-runtime","native-selected-allocation-v1","memory","libcxrt-memory.a","Memory",1},
    {"freestanding-stdexcept","native-freestanding-stdexcept-runtime","native-finite-stdexcept-v1","stdexcept","libcxrt-stdexcept.a","Stdexcept",1},
    {"freestanding-worker","native-freestanding-worker-runtime","native-joinable-worker-v1","worker","libcxrt-worker.a","Worker",2},
    {"freestanding-system-error","native-freestanding-system-error-runtime","native-selected-system-error-v1","systemError","libcxrt-system-error.a","SystemError",1},
    {"freestanding-fs-paths","native-freestanding-fs-paths-runtime","native-counted-fs-paths-v1","fsPaths","libcxrt-fs-paths.a","FsPaths",2},
};
inline bool native_runtime_obligation_capability(const Json& sdk) {
    try {return sdk.at("backend")=="native"&&sdk.at("profile")=="native-freestanding-runtime"&&
        sdk.at("selectedComponents")==native_selected_runtime_components()&&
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
        if(!native_runtime_obligation_capability(sdk)||sdk.at("installedComponents")!=native_selected_runtime_components())return false;
        const auto& components=sdk.at("components");const auto& work=sdk.at("work");
        if(!components.is_object()||components.size()!=7+std::size(native_scoped_runtime_components))return false;
        const auto count=[](const Json& n,uint64_t low,uint64_t high){
            return n.is_number_unsigned()&&n.get<uint64_t>()>=low&&n.get<uint64_t>()<=high;};
        for(const auto& row:native_scoped_runtime_components) {
            const auto base=prefix/"sysroot/usr/lib/cxc"/row.name;const auto& c=components.at(row.name);
            const string work_prefix=row.work;
            if(c.at("available")!=true||c.at("kind")!=row.kind||
               (row.scope&&c.at("scope")!=row.scope)||
               c.at(string(row.kind)=="directory"?"path":"includePath")!=(base/"include").generic_string()||
               !count(c.at("headerFiles"),1,256)||!count(c.at("headerExtentBytes"),1,16ull<<20)||
               work.at(work_prefix+"HeaderFiles")!=c.at("headerFiles")||
               !work.at(work_prefix+"HeaderBytes").is_number_unsigned()||work.at(work_prefix+"HeaderBytes")!=0)
                return false;
            if(row.archive) {
                if(c.at("archive")!=(base/row.archive).generic_string()||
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
        if(event==Json::parse_event_t::object_start)members.emplace_back();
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
           r.at("source")!=source.generic_string()||r.at("object")!=object.generic_string()||
           r.at("objectBytes")!=bytes||r.at("cxxEdition")!=edition||r.at("roleHeader")!=header||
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
           t.at("source")!=source.generic_string()||t.at("cxxEdition")!=edition||
           t.at("safety")!="ordinary-native"||t.at("lowering").at("functions")!=r.at("sourceFunctions")||
           !t.at("imports").empty())return false;
        if(d.at("schema")!="cxc.native-tu-dependencies.v1"||d.at("scope")!="native-tu-dependencies-v1"||
           d.at("accepted")!=true||d.at("complete")!=true||d.at("target")!="linux-x64"||
           d.at("source")!=source.generic_string()||d.at("object")!=object.generic_string()||
           d.at("objectBytes")!=bytes||d.at("cxxEdition")!=edition||d.at("safety")!="ordinary-native"||
           d.at("volatileTime")!=false||d.at("resourceEmbed")!=false)return false;
        unsigned role_inputs=0,source_inputs=0;
        const auto& inputs=d.at("inputs");
        if(!inputs.is_array()||inputs.size()!=d.at("inputIdentities")||inputs.size()!=2)return false;
        for(const auto& item:inputs) {
            if(item.at("path")==header&&item.at("device")==r.at("roleDevice")&&item.at("inode")==r.at("roleInode"))++role_inputs;
            if(item.at("path")==source.generic_string())++source_inputs;
        }
        if(role_inputs!=1||source_inputs!=1||t.at("dependencies")!=Strings{header})return false;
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
                if(row.at("file")!=header)return false;
                ++declarations;
            }
            for(const auto& row:t.at("expressions"))if(row.value("directCall",false)&&row.at("entityId")==*entity) {
                if(row.at("file")!=source.generic_string())return false;
                ++calls;
            }
            if(declarations!=1||calls!=1)return false;
        }
        return true;
    }catch(const Json::exception&){return false;}
}
inline bool native_runtime_obligation_link(const Json& compiled,const Json& report,
    const Path& object,const Path& image,const Json& sdk)
{
    try {
        const auto& link=report.at("runtimeObligationClosure");const auto& p=report.at("proof");
        if(report.at("schema")!="cxc.native-link-facts.v1"||report.at("requested")!="cpu"||
           p.at("accepted")!=true||p.at("validatedInputs")!=true||p.at("validatedImage")!=true||
           p.at("runtimeMappedAllocation")!=false||p.at("executableBytes")!=fs::file_size(image)||
           link.at("schema")!="cxc.native-runtime-obligations-link.v1"||link.at("closed")!=true||
           link.at("caller")!=object.generic_string()||link.at("providerArchive")!=compiled.at("selectedArchive")||
           link.at("providerMember")!=compiled.at("providerMember")||
           p.at("sdkCstdlibMembersSelected")!=1||p.at("sdkStdioMembersSelected")!=1||
           link.at("runtimeArchive")!=sdk.at("components").at("freestanding-stdio").at("archive")||
           link.at("runtimeMember")!="host.obj"||!link.at("runtimeRelocationChecks").is_number_unsigned()||
           link.at("runtimeRelocationChecks")!=7||
           !link.at("providerSymbolChecks").is_number_unsigned()||link.at("providerSymbolChecks")==0)return false;
        for(const auto& component:native_scoped_runtime_components)if(component.archive) {
            const auto& c=sdk.at("components").at(component.name);
            const string field="sdk"+string(component.link);
            if(p.at(field+"Archive")!=c.at("archive")||p.at(field+"MembersDecoded")!=c.at("archiveMembers")||
               !p.at(field+"MembersSelected").is_number_unsigned()||
               p.at(field+"MembersSelected")>p.at(field+"MembersDecoded"))return false;
        }
        const auto& o=compiled.at("obligations").at(0);
        for(const char* k:{"function","section","offset","size","extent","binding","visibility","lowirCorrelation"})
            if(o.at(k)!=link.at(k))return false;
        const auto& sites=link.at("sites");
        if(!sites.is_array()||sites.size()!=4||fs::is_symlink(image)||!fs::is_regular_file(image))return false;
        std::ifstream f(image,std::ios::binary);if(!f)return false;
        const std::array<const char*,4> names={"malloc","free","cxcrt_allocate","cxcrt_deallocate"};
        uint64_t provider=0,runtime=0;std::set<uint64_t> places;
        for(unsigned i=0;i<4;++i) {
            const auto& s=sites.at(i);
            if(s.at("targetName")!=names[i])return false;
            for(const char* k:{"object","section","offset","targetObject","targetSymbol","place","target","imageOffset"})
                if(!s.at(k).is_number_unsigned())return false;
            const auto caller=s.at("object").get<uint64_t>(),callee=s.at("targetObject").get<uint64_t>();
            if(i==0)provider=callee;
            if(i==2)runtime=callee;
            if(!provider||provider==runtime || (i<2&&(caller!=0||callee!=provider)) ||
               (i>=2&&(caller!=provider||callee!=runtime)))return false;
            if(callee>=p.at("objects").get<uint64_t>()||s.at("targetSymbol")==0||!places.insert(s.at("place").get<uint64_t>()).second)return false;
            if(i<2&&s.at("offset")!=o.at("offset").get<uint64_t>()+(i==0?15:35))return false;
            const auto off=s.at("imageOffset").get<uint64_t>(),place=s.at("place").get<uint64_t>(),target=s.at("target").get<uint64_t>();
            if(!off||off>fs::file_size(image)||fs::file_size(image)-off<4||
               place>std::numeric_limits<uint64_t>::max()-4)return false;
            const auto& field=s.at("field");if(!field.is_array()||field.size()!=4)return false;
            unsigned char actual[5]{};f.seekg(static_cast<std::streamoff>(off-1));
            if(!f.read(reinterpret_cast<char*>(actual),5)||actual[0]!=0xe8)return false;
            uint32_t bits=0;
            for(unsigned j=0;j<4;++j){
                if(!field[j].is_number_unsigned()||field[j]!=actual[j+1])return false;
                bits|=uint32_t(actual[j+1])<<(8*j);
            }
            const auto next=place+4;
            if(bits&0x80000000u) {
                const auto mag=uint64_t(UINT32_MAX)-bits+1;
                if(mag>next||next-mag!=target)return false;
            }else if(bits>UINT64_MAX-next||next+bits!=target)return false;
        }
        return true;
    }catch(const Json::exception&){return false;}
}
}
