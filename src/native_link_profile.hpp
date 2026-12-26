// SPDX-License-Identifier: Apache-2.0
#pragma once
#include "cx.hpp"

namespace cx {
inline constexpr std::size_t native_link_report_limit = 1024 * 1024;
inline bool native_link_capability(const Json& info) {
    try {
        return info.value("backend",string{})=="native" &&
               info.value("linkProofScope",string{})=="native-link-scope-v1";
    }catch(const Json::exception&){return false;}
}

// The runtime compiler proof remains separate. This is the actual CPU
// internal linker's accepted structural proof, bound to the fresh
// staged executable size, not a claim of cross-TU Strict verification.
inline std::optional<Json> native_link_report(std::string_view bytes,std::uintmax_t executableBytes,
                                              const Json& sdk) {
    if(bytes.empty() || bytes.size()>native_link_report_limit || executableBytes==0)return {};
    // Reject contradictory duplicate members rather than letting the last
    // occurrence silently replace a required assertion.
    bool duplicate=false;
    std::vector<std::set<string>> members;
    auto callback=[&](int,Json::parse_event_t event,Json& value) {
        switch(event) {
        case Json::parse_event_t::object_start: members.emplace_back(); break;
        case Json::parse_event_t::key:
            if(!members.back().insert(value.get<string>()).second)duplicate=true;
            break;
        case Json::parse_event_t::object_end: members.pop_back(); break;
        default: break;
        }
        return true;
    };
    auto report=Json::parse(bytes,callback,false);
    if(duplicate || !report.is_object())return {};
    try {
        if(report.at("schema")!="cxc.native-link-facts.v1" || report.at("requested")!="cpu")return {};
        const auto& proof=report.at("proof");
        if(proof.at("sdkScope")!="native-sdk-installed-v1" ||
           proof.at("sdkRoot")!=sdk.at("root") || proof.at("sdkSysroot")!=sdk.at("sysroot") ||
           proof.at("sdkRuntimeArchive")!=sdk.at("components").at("libraries").at("path") ||
           !proof.at("sdkRuntimeMembersDecoded").is_number_unsigned() ||
           !proof.at("sdkRuntimeMembersSelected").is_number_unsigned() ||
           proof.at("sdkRuntimeMembersDecoded")!=sdk.at("work").at("archiveMembers") ||
           proof.at("sdkRuntimeMembersSelected")>proof.at("sdkRuntimeMembersDecoded"))return {};
        const bool system=sdk.at("components").contains("system");
        if(system) {
            const auto& component=sdk.at("components").at("system");
            if(proof.at("sdkSystemArchive")!=component.at("archive")||
               !proof.at("sdkSystemMembersDecoded").is_number_unsigned()||
               !proof.at("sdkSystemMembersSelected").is_number_unsigned()||
               proof.at("sdkSystemMembersDecoded")!=component.at("archiveMembers")||
               proof.at("sdkSystemMembersSelected")>proof.at("sdkSystemMembersDecoded"))return {};
        }else if(proof.contains("sdkSystemArchive")||proof.contains("sdkSystemMembersDecoded")||proof.contains("sdkSystemMembersSelected")) {
            if(proof.at("sdkSystemArchive")!=""||!proof.at("sdkSystemMembersDecoded").is_number_unsigned()||
               !proof.at("sdkSystemMembersSelected").is_number_unsigned()||
               proof.at("sdkSystemMembersDecoded")!=0||proof.at("sdkSystemMembersSelected")!=0)return {};
        }
        const bool network=sdk.at("components").contains("network");
        if(network) {
            const auto& component=sdk.at("components").at("network");
            if(proof.at("sdkNetworkArchive")!=component.at("archive")||
               !proof.at("sdkNetworkMembersDecoded").is_number_unsigned()||
               !proof.at("sdkNetworkMembersSelected").is_number_unsigned()||
               proof.at("sdkNetworkMembersDecoded")!=component.at("archiveMembers")||
               proof.at("sdkNetworkMembersSelected")>proof.at("sdkNetworkMembersDecoded"))return {};
        }else if(proof.contains("sdkNetworkArchive")||proof.contains("sdkNetworkMembersDecoded")||proof.contains("sdkNetworkMembersSelected")) {
            if(proof.at("sdkNetworkArchive")!=""||!proof.at("sdkNetworkMembersDecoded").is_number_unsigned()||
               !proof.at("sdkNetworkMembersSelected").is_number_unsigned()||
               proof.at("sdkNetworkMembersDecoded")!=0||proof.at("sdkNetworkMembersSelected")!=0)return {};
        }
        if(proof.at("scope")!="native-link-scope-v1" || proof.at("target")!="linux-x86_64" ||
           proof.at("linker")!="cxclinker" || proof.at("runtimeScope")!="native-runtime-scope-v1" ||
           proof.at("accepted")!=true ||
           proof.at("validatedInputs")!=true || proof.at("validatedImage")!=true)return {};
        for(const auto* key:{"objects","archiveInputs","archiveMembersDecoded","archiveMembersSelected",
                             "inputSectionsChecked","inputSymbolsChecked","inputRelocationsChecked",
                             "sections","symbols","relocations","entryAddress","textBytes","rodataBytes",
                             "dataBytes","bssBytes","executableBytes","runtimeMemberRequests","runtimeMemberHits",
                             "runtimeMembersBuilt","runtimeCoreObjects","runtimeSupportObjects","runtimeEhMembers",
                             "runtimeRttiMembers","runtimeTlsFileBytes","runtimeTlsMemoryBytes",
                             "runtimeTlsBlockBytes","runtimeTlsRelocations"})
            if(!proof.at(key).is_number_unsigned())return {};
        if(proof.at("objects")==0 || proof.at("sections")==0 || proof.at("symbols")==0 ||
           proof.at("textBytes")==0 || proof.at("entryAddress")==0 ||
           proof.at("executableBytes")!=executableBytes ||
           proof.at("archiveMembersSelected")>proof.at("archiveMembersDecoded"))return {};
        const auto count=[&](const char* name){return proof.at(name).get<std::uint64_t>();};
        const auto requested=count("runtimeMemberRequests"), hits=count("runtimeMemberHits");
        const auto objects=count("objects"), core=count("runtimeCoreObjects");
        const auto fileBytes=count("runtimeTlsFileBytes"), memoryBytes=count("runtimeTlsMemoryBytes");
        const auto blockBytes=count("runtimeTlsBlockBytes"), relocations=count("runtimeTlsRelocations");
        if(requested<hits || requested-hits!=count("runtimeMembersBuilt") ||
           objects<core || objects-core<count("runtimeSupportObjects") ||
           fileBytes>memoryBytes || !proof.at("runtimeTlsStartup").is_boolean())return {};
        if(proof.at("runtimeTlsStartup").get<bool>()) {
            if(memoryBytes==0 || blockBytes<memoryBytes)return {};
        }else if(fileBytes || memoryBytes || blockBytes || relocations)return {};
        for(const auto* group:{"symbols","archives","relocations"}) {
            const auto& device=report.at(group);
            if(!device.at("cpu").is_number_unsigned() || !device.at("gpu").is_number_unsigned() ||
               device.at("gpu")!=0)return {};
        }
        for(const auto* counter:{"pc64Gpu","fallbackSections"}) {
            const auto& value=report.at("relocations").at(counter);
            if(!value.is_number_unsigned() || value!=0)return {};
        }
        return report;
    }catch(const Json::exception&){return {};}
}
}
