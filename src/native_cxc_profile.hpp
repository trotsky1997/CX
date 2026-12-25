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
inline bool native_scalar_strict_capability(const Json& info) {
    try {
        return info.value("backend",string{})=="native" &&
            info.value("frontend",string{})=="CXCfronted" &&
            info.value("safetyFrontend",string{})=="cxc.native.safety.v1" &&
            info.value("safetyScope",string{})=="native-scalar-scope-v1" &&
            info.contains("fullStrict") && info.at("fullStrict")==false;
    } catch(const Json::exception&) {return false;}
}
// An accepted v1 report contains only the policy and summary: any diagnostic,
// unsupported event, incomplete/malformed record or unsafe grant fails closed.
inline std::optional<Json> native_scalar_strict_report(std::string_view bytes) {
    if(bytes.empty() || bytes.size()>1024*1024)return {};
    std::istringstream stream{string(bytes)};
    string line; Json events=Json::array();
    while(std::getline(stream,line)) {
        if(events.size()>=2 || line.empty())return {};
        auto entry=Json::parse(line,nullptr,false);
        if(!entry.is_object())return {};
        events.push_back(std::move(entry));
    }
    if(events.size()!=2)return {};
    try {
        const auto& p=events.at(0);const auto& s=events.at(1);
        if(p.at("kind")!="policy" || p.at("schema")!="cxc.native.safety.v1" ||
           p.at("mode")!=1 || !p.at("mode").is_number_integer() ||
           p.at("backend")!="native" || p.at("frontend")!="CXCfronted" ||
           p.at("scope")!="native-scalar-scope-v1" || p.at("fullStrict")!=false ||
           s.at("kind")!="summary" || s.at("accepted")!=true) return {};
        for(auto name:{"errors","unsafe","functions","initializedFunctions","initializationPartitions"})
            if(!s.at(name).is_number_unsigned())return {};
        if(s.at("errors")!=0 || s.at("unsafe")!=0 || s.at("functions")==0 ||
           s.at("functions")!=s.at("initializedFunctions"))return {};
        return Json{{"policy",p},{"summary",s}};
    }catch(const Json::exception&){return {};}
}
inline Path native_scalar_strict_sidecar(Path object) {
    object += ".native-safety.jsonl";
    return object;
}
}
