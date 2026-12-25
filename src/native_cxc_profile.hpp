// SPDX-License-Identifier: Apache-2.0
#pragma once
#include "cx.hpp"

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
}
