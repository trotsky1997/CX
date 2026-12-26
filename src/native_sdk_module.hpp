// SPDX-License-Identifier: Apache-2.0
#pragma once
#include "native_module_importer.hpp"
namespace cx {
inline bool native_sdk_module_requested(const Plan& plan) {
    for(const auto& [id,node]:plan.nodes)
        if(node.cfg.value("native",Json::object()).value("sdkComponent",string{})=="modules")return true;
    return false;
}
struct NativeSdkModuleApplication {string app,source,output;};
inline NativeSdkModuleApplication native_sdk_module_application(const Plan& plan,const Options& opt) {
    if(!native_sdk_module_requested(plan) || plan.roots.size()!=1 || plan.nodes.size()!=1 ||
       plan.target.id!="linux-x64" || !opt.offline || opt.execution_mode!="ordinary-module" ||
       (opt.command!="build" && opt.command!="run"))
        fail("module","installed Native SDK modules require an explicit ordinary-module --offline local application");
    const auto& app=plan.nodes.at(plan.roots.front());const auto& cfg=app.cfg;
    const auto& n=cfg.at("native");
    if(app.is_host || !app.registry.is_null() || !app.deps.empty() || !app.private_deps.empty() ||
       !app.dev_deps.empty() || !app.tools.empty() || n.value("kind",string{})!="app" ||
       n.value("sdkComponent",string{})!="modules" || n.value("modules",false)!=true ||
       cfg.at("cpp")!=23 || cfg.contains("exports") || !cfg.value("generate",Json::object()).empty() ||
       !cfg.value("safety",Json::object()).empty() || cfg.contains("cuda") ||
       cfg.value("toolchain",Json::object()).value("runtime",string("auto"))!="auto" ||
       opt.cuda || opt.asan || opt.ubsan || opt.tsan || opt.static_runtime || opt.allow_tools ||
       opt.compile_facts || opt.analyzer_collect_semantic || opt.deny_warnings ||
       (!opt.runtime.empty() && opt.runtime!="auto") ||
       (!opt.compile_device.empty() && opt.compile_device!="cpu" && opt.compile_device!="auto"))
        fail("module","unsupported installed Native SDK module application configuration; use C++23");
    const auto required=cfg.value("requires",Json::object());
    for(const auto& [key,value]:required.items())
        if((value.is_boolean() && value.get<bool>()) || (key=="proposals" && !value.empty()))
            fail("module","installed Native SDK module application has unproved feature requirements");
    static const std::set<string> allowed={"kind","output","outputDev","outputRelease","sources","sourcesRelease",
                                          "modules","sdkComponent","arguments"};
    for(const auto& [key,value]:n.items())
        if(!allowed.contains(key))fail("module","unsupported installed SDK module native."+key);
    const auto sources=native_sources(n,opt.release).get<Strings>();
    if(sources.size()!=1 || (Path(sources.front()).extension()!=".cpp" &&
       Path(sources.front()).extension()!=".cc" && Path(sources.front()).extension()!=".cxx"))
        fail("module","installed Native SDK module application needs one ordinary C++ source");
    const auto output=n.value(opt.release?"outputRelease":"outputDev",n.value("output",string("application")));
    if(output.empty() || Path(output).filename()!=Path(output) || output=="." || output=="..")
        fail("module","installed Native SDK module application needs a single local output name");
    return {app.id,sources.front(),output};
}
} // namespace cx
