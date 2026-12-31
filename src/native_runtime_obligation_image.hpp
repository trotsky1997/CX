// SPDX-License-Identifier: Apache-2.0
#pragma once
#include "native_runtime_obligation.hpp"
#include <array>
#include <fstream>
#include <limits>

namespace cx {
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
