// SPDX-License-Identifier: Apache-2.0
#pragma once
#include "cx.hpp"
#include <sstream>

namespace cx {
// Native-only CXC is an actual independently built SDK, not a GNU driver
// with a speculative backend switch. This stage supports only the known
// native Linux x64 identity, without a GCC vendor/cc1plus claim.
struct NativeCxcIdentity { string version, triple; };
inline std::optional<NativeCxcIdentity> native_cxc_identity(const Json& info,
                                                            std::string_view host_id) {
    try {
        if(host_id!="linux-x64" || !info.is_object() ||
           info.value("schema","")!="cxc.driver.v1" || info.value("backend","")!="native" ||
           info.value("available",false)!=true || info.value("inProcess",false)!=true ||
           !info.contains("gnuDriver") || !info["gnuDriver"].is_null() ||
           info.at("backendSelection").value("selected","")!="native") return {};
        const auto& target=info.at("targetSelection");
        if(target.value("selected","")!="linux" || target.value("status","")!="known" ||
           target.value("pointerBytes",0)!=8 || target.value("longBytes",0)!=8) return {};
        auto version=info.at("version").get<string>();
        if(version.empty())return {};
        return NativeCxcIdentity{std::move(version),"x86_64-linux"};
    } catch(const Json::exception&) {return {};}
}
inline bool native_cxc_sdk(const Compiler& cc) {
    return cc.family=="cxc" && cc.compile_device_backend=="native" &&
           cc.engine_version.empty();
}

inline bool native_strict_request(const Options& opt) {
    return opt.compiler == "native-strict";
}
inline bool native_constant_strict_capability(const Json& info) {
    try {
        return info.value("backend",string{})=="native" &&
            info.value("frontend",string{})=="CXCfronted" &&
            info.value("safetyFrontend",string{})=="cxc.native.safety.v1" &&
            info.value("safetyScope",string{})=="native-constant-scope-v1" &&
            info.contains("fullStrict") && info.at("fullStrict")==false;
    } catch(const Json::exception&) {return false;}
}
// The unique S07 compiler scope has two record kinds surrounding zero or
// more actual diagnostics. Verify the envelope before exposing either
// accepted or rejected reports; never synthesize borrow/type facts from
// compiler stderr, object bytes, or absent records.
inline std::optional<Json> native_constant_strict_evidence(std::string_view bytes) {
    constexpr std::size_t max_events=4098;
    if(bytes.empty() || bytes.size()>1024*1024 || bytes.back()!='\n')return {};
    std::istringstream stream{string(bytes)};
    string line; Json events=Json::array();
    while(std::getline(stream,line)) {
        if(events.size()>=max_events || line.empty())return {};
        auto entry=Json::parse(line,nullptr,false);
        if(!entry.is_object())return {};
        events.push_back(std::move(entry));
    }
    if(events.size()<2)return {};
    try {
        const auto& p=events.front();const auto& s=events.back();
        if(p.at("kind")!="policy" || p.at("schema")!="cxc.native.safety.v1" ||
           p.at("mode")!=1 || !p.at("mode").is_number_integer() ||
           p.at("backend")!="native" || p.at("frontend")!="CXCfronted" ||
           p.at("scope")!="native-constant-scope-v1" || p.at("fullStrict")!=false ||
           s.at("kind")!="summary" || !s.at("accepted").is_boolean())return {};
        for(auto name:{"errors","unsafe","functions","initializedFunctions","initializationPartitions",
                       "referenceBindings","closedAliasReads","typeIdentityChecks","lookupIdentityChecks",
                       "conversionChecks","selectedCallChecks","templateInstanceChecks","templateCallChecks","templateInstanceReuses",
                       "constraintSelectionChecks","specializationChecks","normalizedConstraintSelectionChecks",
                       "constantValueChecks","constantCallChecks"})
            if(!s.at(name).is_number_unsigned())return {};
        if(s.at("unsafe")!=0 || s.at("errors")!=events.size()-2)return {};
        Json diagnostics=Json::array();
        for(std::size_t i=1;i+1<events.size();++i) {
            const auto& d=events.at(i);
            if(d.at("kind")!="diagnostic" || !d.at("code").is_string() ||
               d.at("code").get_ref<const string&>().empty() ||
               !d.at("file").is_string() || d.at("file").get_ref<const string&>().empty() ||
               !d.at("line").is_number_unsigned() || !d.at("column").is_number_unsigned() ||
               !d.at("message").is_string() || !d.at("unsupported").is_boolean())return {};
            diagnostics.push_back(d);
        }
        const bool accepted=s.at("accepted").get<bool>();
        if(accepted) {
            if(!diagnostics.empty() || s.at("functions")==0 ||
               s.at("functions")!=s.at("initializedFunctions") ||
               (s.at("closedAliasReads")!=0 && s.at("referenceBindings")==0))return {};
        } else if(diagnostics.empty())return {};
        return Json{{"policy",p},{"summary",s},{"diagnostics",std::move(diagnostics)}};
    }catch(const Json::exception&){return {};}
}
inline std::optional<Json> native_constant_strict_report(std::string_view bytes) {
    auto evidence=native_constant_strict_evidence(bytes);
    if(!evidence || !evidence->at("summary").at("accepted").get<bool>())return {};
    return Json{{"policy",evidence->at("policy")},{"summary",evidence->at("summary")}};
}
inline Path native_constant_strict_sidecar(Path object) {
    object += ".native-safety.jsonl";
    return object;
}
}
