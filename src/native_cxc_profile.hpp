// SPDX-License-Identifier: Apache-2.0
#pragma once
#include "cx.hpp"
#include "native_jsonl_lines.hpp"
#include "native_cxc_identity.hpp"
#include "native_cxc_edition.hpp"
#include "native_strict_summary_contract.hpp"
#include <optional>

namespace cx {
// Native-only CXC is an actual independently built SDK, not a GNU driver
// with a speculative backend switch. This stage supports only the known
// native Linux x64 identity, without a GCC vendor/cc1plus claim.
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
        return NativeCxcIdentity{std::move(version)};
    } catch(const Json::exception&) {return {};}
}
inline bool native_cxc_sdk(const Compiler& cc) {
    return cc.family=="cxc" && cc.compile_device_backend=="native" &&
           cc.engine_version.empty();
}

inline bool native_strict_request(const Options& opt) {
    return opt.compiler == "native-strict";
}
inline bool native_runtime_strict_capability(const Json& info) {
    try {
        return info.value("backend",string{})=="native" &&
            info.value("frontend",string{})=="CXCfronted" &&
            info.value("safetyFrontend",string{})=="cxc.native.safety.v1" &&
            info.value("safetyScope",string{})=="native-runtime-scope-v1" &&
            info.value("strictRuleScope",string{})=="native-language-rules-v1" &&
            info.contains("fullStrict") && info.at("fullStrict")==false;
    } catch(const Json::exception&) {return false;}
}
// The unique S14 compiler scope has two record kinds surrounding zero or
// more actual diagnostics. Verify the envelope before exposing either
// accepted or rejected reports; never synthesize borrow/type facts from
// compiler stderr, object bytes, or absent records.
inline std::optional<Json> native_runtime_strict_evidence(std::string_view bytes,int expected_edition) {
    if(!native_supported_edition(expected_edition))return {};
    detail::NativeJsonlLines lines(bytes);
    if(!lines.valid())return {};
    std::string_view line; Json events=Json::array();
    for(;;) {
        const auto step=lines.next(line);
        if(step==detail::NativeJsonlLines::Step::done)break;
        if(step!=detail::NativeJsonlLines::Step::row)return {};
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
           p.at("scope")!="native-runtime-scope-v1" || p.at("rulesScope")!="native-language-rules-v1" ||
           p.at("coreUnionScope")!="native-core-active-union-v1" ||
           p.at("coreArrayScope")!="native-core-fixed-array-v1" ||
           p.at("coreByteScope")!="native-core-byte-array-v1" ||
           p.at("fullStrict")!=false ||
           !p.at("cxxEdition").is_number_unsigned() || p.at("cxxEdition")!=expected_edition ||
           s.at("kind")!="summary" || !s.at("accepted").is_boolean())return {};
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
        const auto count=[&](const char* key,std::uint64_t& n) {
            const auto& value=s.at(key);if(!value.is_number_unsigned())return false;n=value.get<std::uint64_t>();return true;
        };
        const auto flag=[&](const char* key,bool& n) {
            const auto& value=s.at(key);if(!value.is_boolean())return false;n=value.get<bool>();return true;
        };
        if(!native_strict_summary_contract(count,flag,accepted,diagnostics.size()))return {};
        return Json{{"policy",p},{"summary",s},{"diagnostics",std::move(diagnostics)}};
    }catch(const Json::exception&){return {};}
}
inline std::optional<Json> native_runtime_strict_report(std::string_view bytes,int expected_edition) {
    auto evidence=native_runtime_strict_evidence(bytes,expected_edition);
    if(!evidence || !evidence->at("summary").at("accepted").get<bool>())return {};
    return Json{{"policy",evidence->at("policy")},{"summary",evidence->at("summary")}};
}
inline Path native_runtime_strict_sidecar(Path object) {
    object += ".native-safety.jsonl";
    return object;
}
}
