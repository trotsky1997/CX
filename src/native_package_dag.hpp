// SPDX-License-Identifier: Apache-2.0
#pragma once
#include "cx.hpp"
#include "cx_test_runner.hpp"
#include "native_sources.hpp"
#include "native_cxc_profile.hpp"
#include "native_cpp2_profile.hpp"
#include "native_sdk_discovery.hpp"
#include "cps_consumer.hpp"
namespace cx {
inline bool ordinary_native_dag(const Options& opt) {
    return opt.execution_mode=="ordinary-native";
}
// S40 is the separately requested ordinary bootstrap. Never choose this
// profile by inspecting a path, package name or an installed compiler.
inline bool native_ordinary_bootstrap(const Options& opt) {
    return opt.bootstrap_stage=="S40" && ordinary_native_dag(opt) && opt.offline &&
           (opt.command=="build" || opt.command=="test") && !opt.strict && !opt.verified &&
           !opt.release && !opt.typed_facts && (opt.compile_device.empty() || opt.compile_device=="cpu") &&
           (opt.compiler.empty() || opt.compiler=="cxc");
}
// Strict has a different action owner, storage and promotion boundary.
// Only the authored source selection and Linux target contract are shared.
inline bool native_strict_bootstrap(const Options& opt) {
    return opt.bootstrap_stage=="S40strict" && opt.execution_mode=="compile" &&
           opt.command=="build" && opt.offline && opt.compiler=="cxc" && opt.compile_device=="cpu" &&
           !opt.strict && !opt.verified && !opt.release && !opt.typed_facts && !opt.impact_facts;
}
inline bool native_bootstrap_dag(const Options& opt) {
    return native_ordinary_bootstrap(opt) || native_strict_bootstrap(opt);
}
inline bool native_dag_kind_allowed(std::string_view kind,std::string_view command,bool root) {
    if(!root)return kind=="static";
    if(command=="test")return kind=="test";
    if(command=="run")return kind=="app";
    return command=="build" && (kind=="app" || kind=="test");
}
inline bool native_dag_compile_option_allowed(std::string_view key) {
    return key=="includes" || key=="systemIncludes" || key=="defines";
}
inline bool native_dag_runner_allowed(const Options& opt, std::string_view kind, bool root) {
    return root && kind=="test" && opt.command=="test" && native_ordinary_bootstrap(opt);
}
// Suite::run_native overlays each invocation onto the native contract.
// Admit only execution arguments. An invocation cannot change the program,
// switch to a different runner, or redirect its execution directory.
inline bool native_dag_cases_allowed(const Json& native, const Options& opt, bool root) {
    if (!native_dag_runner_allowed(opt,native.at("kind").get<string>(),root) ||
        native.contains("testRunner") || native.contains("test-runner"))
        return false;
    const auto& cases=native.at("tests");
    if (!cases.is_array() || cases.empty())return false;
    std::set<string> labels;
    for (const auto& item:cases) {
        if (!item.is_object() || !item.contains("label") || !item.at("label").is_string() ||
            item.at("label").get_ref<const string&>().empty() ||
            !labels.insert(item.at("label").get<string>()).second)return false;
        for (const auto& [key,value]:item.items())
            if (key!="label" && key!="arguments" && key!="inputs" && key!="tags" && key!="timeout")
                return false;
    }
    return true;
}
// A registered test is executed by Suite::run_native and must produce a
// validated cx-test report. Never treat its exit code as a plain unit result.
inline void validate_native_dag_runner(const Json& native, const Options& opt, bool root) {
    if (!native.contains("testRunner") && !native.contains("test-runner")) return;
    if (!native_dag_runner_allowed(opt, native.at("kind").get<string>(), root))
        fail("dag","ordinary-native test runners require an offline bootstrap test root");
    if (native.contains("testRunner") && native.contains("test-runner"))
        fail("dag","duplicate native test runner");
    const auto& runner = native.at(native.contains("testRunner") ? "testRunner" : "test-runner");
    // Keep the ordinary profile local to the workspace. Custom execution
    // directories and inherited environments require separate input tracking.
    for (const auto& [key,value] : runner.items())
        if (key!="kind" && key!="name" && key!="nameRegex" && key!="tag" && key!="id" &&
            key!="repeat" && key!="failFast" && key!="seed" && key!="maxInvocations")
            fail("dag","unsupported ordinary Native test runner option "+key);
    (void)cx_test_target(native);
}
// Source and target shape only, never a transferable Strict proof.
// Source packages are workspace-local; installed CPS leaves have the
// separately validated explicit managed prefix boundary.
inline void validate_native_package_dag(const Plan& plan,const Options& opt) {
    const bool bootstrap=native_bootstrap_dag(opt);
    if(!opt.offline || plan.target.id!="linux-x64" || plan.target.id!=host().id ||
       plan.roots.size()!=1 || plan.nodes.empty() ||
       (plan.nodes.size()==1 && !bootstrap && !native_sdk_headers_requested(plan) && !native_sdk_system_requested(plan) &&
        !native_sdk_network_requested(plan) && !native_cpp2_requested(plan,opt)) || plan.nodes.size()>4096 ||
       (opt.command!="build" && opt.command!="run" && opt.command!="test"))
        fail("dag","ordinary-native requires an offline local Linux x64 package DAG with one app/test root");
    if(opt.strict || opt.verified || opt.portable || opt.cuda || opt.asan || opt.ubsan || opt.tsan ||
       opt.static_runtime || opt.allow_tools || opt.compile_facts || opt.analyzer_collect_semantic ||
       opt.deny_warnings || !opt.modules.empty() || !opt.entry.empty() || opt.action=="list" ||
       (!opt.runtime.empty() && opt.runtime!="auto") ||
       (!opt.compile_device.empty() && opt.compile_device!="cpu" && opt.compile_device!="auto"))
        fail("dag","ordinary-native does not admit extra execution or unproved safety/backend options");
    const auto& selected=plan.roots.front();
    std::set<Path> seen;
    std::size_t unit_count=0;
    for(const auto& id:plan.order) {
        const auto& node=plan.nodes.at(id);
        if(installed_cps(node)) {
            if(native_strict_bootstrap(opt))fail("dag","S40strict does not accept installed CPS objects");
            if(id==selected||node.is_host||!node.registry.is_null()||!node.deps.empty()||
               !node.dev_deps.empty()||!node.tools.empty()||!node.private_deps.empty()||
               !node.cfg.contains("installedCps")||!node.cfg.at("installedCps").contains("nativeMaterial"))
                fail("dag","ordinary-native installed CPS must be a validated selected target leaf");
            continue;
        }
        if(node.is_host || !node.registry.is_null() || !inside(plan.root,node.dir) ||
           !node.cfg.contains("native") || !node.tools.empty() ||
           !node.cfg.at("generate").empty() || node.cfg.contains("cuda") ||
           (!bootstrap && !node.cfg.value("safety",Json::object()).empty()))
            fail("dag","ordinary-native requires authored local native source packages without tools or safety-policy overrides: "+id);
        const auto& cfg=node.cfg;
        const auto& n=cfg.at("native");
        const auto kind=n.at("kind").get<string>();
        if(!native_dag_kind_allowed(kind,opt.command,id==selected))
            fail("dag","ordinary-native requires one executable root and static source-package dependencies: "+id);
        validate_native_dag_runner(n,opt,id==selected);
        if (n.contains("tests") && !native_dag_cases_allowed(n,opt,id==selected))
            fail("dag","ordinary-native requires explicit local test cases on a bootstrap test root");
        const auto& required=cfg.at("requires");
        if((n.value("modules",false) && !bootstrap) ||
           cfg.value("toolchain",Json::object()).value("runtime",string("auto"))!="auto" ||
           !native_supported_edition(cfg.at("cpp").get<int>()))
            fail("dag","ordinary-native package is outside the current CPU source-only language scope: "+id);
        for(const auto& [key,value]:required.items())
            if(!bootstrap && ((value.is_boolean() && value.get<bool>()) || (key=="proposals" && !value.empty())))
                fail("dag","ordinary-native does not admit unproved feature requirements: "+key);
        const auto directory=n.value("directory",string("."));
        const auto cwd=directory=="."?plan.root:local(plan.root,directory,"native package directory");
        if(!fs::is_directory(cwd))fail("dag","missing native package directory: "+directory);
        std::set<string> allowed={"kind","sources","sourcesRelease","modules","directory",
            "common","dev","release","gnu","output","outputDev","outputRelease","label",
            "arguments","tags","inputs","timeout","testRunner","test-runner"};
        if (bootstrap) {
            allowed.insert({"link","linkOrder","linkRelease","moduleInterfaces","reproducible","target","tests"});
            const auto platform=n.value("target",Json::object()).value(plan.target.id,Json::object());
            for (const auto& [key,value]:platform.items())
                if (key!="link" && key!="common" && !value.empty())
                    fail("dag","unsupported ordinary Native target option "+key);
            const auto safety=cfg.value("safety",Json::object());
            if (!safety.empty() && (id==selected || kind!="static" ||
                safety.value("mode",string{})!="strict" || safety.value("unsafe",string{})!="categorized"))
                fail("dag","only a static dependency may declare categorized Strict requirements");
        }
        for(const auto& [key,value]:n.items()) {
            if(!allowed.contains(key) && !(id==selected&&key=="sdkComponent"&&(value=="core-headers"||value=="system"||value=="network")) && !value.empty())
                fail("dag","ordinary-native cannot execute native."+key+" in "+id);
            if(!bootstrap && id!=selected && (key=="output" || key=="outputDev" || key=="outputRelease"))
                fail("dag","ordinary-native static dependencies produce object sets, not named archives: "+id);
        }
        for(const char* profile:{"common",opt.release?"release":"dev","target"}) {
            const auto options=string(profile)=="target"?n.value("target",Json::object())
                .value(plan.target.id,Json::object()).value("common",Json::object()):n.value(profile,Json::object());
            for(const auto& [key,value]:options.items())
                if(!native_dag_compile_option_allowed(key) && !(bootstrap && key=="flags") && !value.empty())
                    fail("dag","ordinary-native cannot execute native."+string(profile)+"."+key);
            if (bootstrap)for(const auto& flag:options.value("flags",Strings{}))
                if(flag!="-Wall" && flag!="-Wextra" && flag!="-Wpedantic")
                    fail("dag","unsupported ordinary Native warning or code generation option "+flag);
            for(const char* key:{"includes","systemIncludes"})
                for(const auto& dir:options.value(key,Strings{})) {
                    const auto p=dir=="."?plan.root:local(plan.root,dir,"native package include");
                    if(!fs::is_directory(p))fail("dag","missing local native package include: "+dir);
                }
            for(const auto& def:options.value("defines",Strings{}))
                if(def.empty() || def.find_first_of("\r\n")!=string::npos || def.find('\0')!=string::npos)
                    fail("dag","invalid native package macro");
        }
        const auto sources=native_sources(n,opt.release).get<Strings>();
        // A file selected independently by an archive and a downstream
        // executable can have different defines, includes or language flags.
        if(bootstrap)seen.clear();
        unit_count+=sources.size();
        if(sources.empty() || sources.size()>4096 || unit_count>16383)
            fail("dag","ordinary-native source set is empty or exceeds its source budget");
        for(const auto& relative:sources) {
            const auto p=local(plan.root,relative,"native package source");
            const auto ext=p.extension();
            if((ext!=".cpp" && ext!=".cc" && ext!=".cxx" && ext!=".cpp2" &&
                !(bootstrap && ext==".cppm" && n.value("modules",false))) ||
               !fs::is_regular_file(p) || p!=(plan.root/path(relative)).lexically_normal() ||
               !seen.insert(p).second)
                fail("dag","ordinary-native requires distinct regular local C++ sources: "+relative);
        }
    }
}
inline Strings native_dag_compile_arguments(const Plan& plan,const Node& node,const Options& opt,
                                          const Compiler& cc,const Path& source,const Path& object,bool cps_selected=false,
                                          const Strings& system_includes={}) {
    const auto& n=node.cfg.at("native");
    Strings args={"-std="+string(n.value("gnu",false)?"gnu++":"c++")+node.cfg.at("cpp").dump(),
        "-fdiagnostics-color=never"};
    cc.runtime_flags(args);
    args.insert(args.end(),{"-nostdinc","-nostdinc++",native_sdk_sysroot_argument(cc.native_sdk_discovery),
                             opt.release?"-O2":"-O0"});
    if(n.value("sdkComponent",string{})=="core-headers")native_sdk_append_core_headers(args,cc.native_sdk_discovery);
    if(n.value("sdkComponent",string{})=="system")native_sdk_append_system(args,cc.native_sdk_discovery);
    if(n.value("sdkComponent",string{})=="network")native_sdk_append_runtime(args,cc.native_sdk_discovery,"network");
    if (native_bootstrap_dag(opt)) {
        args.insert(args.end(),{"--target=linux","-ffreestanding","--sdk-component=freestanding-runtime",
            "-D__CX_NATIVE_SYSTEM_ABI__=1","-fno-strict-aliasing"});
        language_flags(args,cc,node.cfg);
    }
    for(const char* profile:{"common",opt.release?"release":"dev","target"}) {
        const auto options=string(profile)=="target"?n.value("target",Json::object())
            .value(plan.target.id,Json::object()).value("common",Json::object()):n.value(profile,Json::object());
        for(const auto& flag:options.value("flags",Strings{}))args.push_back(flag);
        for(const auto& def:options.value("defines",Strings{}))args.push_back("-D"+def);
        for(const char* key:{"includes","systemIncludes"})
            for(const auto& dir:options.value(key,Strings{}))
                args.insert(args.end(),{string(key)=="includes"?"-I":"-isystem",
                    u8(dir=="."?plan.root:local(plan.root,dir,"native package include"))});
    }
    for(const auto& dir:system_includes)args.insert(args.end(),{"-I",dir});
    if(cps_selected)native_cps_compile_arguments(args,plan,node,opt.command=="test");
    args.insert(args.end(),{"-c",u8(source),"-o",u8(object)});
    return args;
}
} // namespace cx
