// SPDX-License-Identifier: Apache-2.0
#pragma once
#include "native_incremental_cache.hpp"
#include "native_dag_transaction.hpp"
#include <chrono>
#include "native_link_profile.hpp"
#include "native_sdk_discovery.hpp"
#include "cps_consumer.hpp"
#include "link.hpp"
namespace cx {
inline bool native_incremental_tu_binding(const NativeIncrementalDeps& deps,const Path& object,
                                          std::uint64_t size,std::string_view safety) {
    try {
        const auto raw=path(deps.report.at("object").get<string>());
        const bool same=raw==object ||
            (raw.filename()==object.filename() && raw.parent_path().parent_path()==object.parent_path().parent_path() &&
             raw.parent_path().filename()==Path(".pending-"+object.parent_path().filename().string()));
        return same && deps.report.at("objectBytes").is_number_unsigned() &&
            deps.report.at("objectBytes")==size && deps.report.at("safety")==safety;
    }catch(const Json::exception&){return false;}
}
inline void native_incremental_require_current(NativeIncrementalCache& cache,const NativeIncrementalDeps& deps) {
    if(deps.cacheable && !cache.inputs_current(deps.observed_inputs,deps.absent_paths))
        fail("incremental","Native input content or lookup changed during the current build");
}
inline Json native_incremental_context(const Plan& plan,const Compiler& cc,const Options& opt,const string& scope) {
    return {{"scope",scope},{"request",plan.lock_request},{"target",plan.target.id},
        {"release",opt.release},{"driver",u8(cc.exe)},{"driverDigest",cc.driver_digest},
        {"sdkRoot",cc.native_sdk_discovery.at("root")},{"capabilities",cc.native_sdk_discovery.at("capabilities")},
        {"sdkComponents",cc.native_sdk_discovery.at("selectedComponents")}};
}
inline std::vector<Path> native_incremental_input_roots(const Plan& plan,const Compiler& cc) {
    std::vector<Path> roots{plan.root,path(cc.native_sdk_discovery.at("sysroot").get<string>())};
    // Only real selected managed CPS input roots, never arbitrary paths
    // from a retained cache record. Output trust stays project-local.
    for(const auto& [id,node]:plan.nodes)if(installed_cps(node)) {
        const auto& root=node.dir;
        if(std::find(roots.begin(),roots.end(),root)==roots.end())roots.push_back(root);
    }
    return roots;
}
inline Json native_incremental_object_key(const Path& file) {
    auto identity=native_incremental_content(file);
    if(!identity)fail("incremental","missing current Native object content identity");
    return {{"bytes",identity->at("bytes")},{"digest",identity->at("digest")}};
}
struct NativeIncrementalLink {
    Path app;
    Json details,action,inputs;
    Strings args;
    std::optional<NativeIncrementalHit> hit;
    bool linked=false;
};
inline NativeIncrementalLink native_incremental_link(NativeIncrementalCache& cache,const Plan& plan,
    const Compiler& cc,const Options& opt,const Strings& objects,NativeDagTransaction& tx,
    const string& name,const string& kind,bool force) {
    const auto started=std::chrono::steady_clock::now();
    NativeIncrementalLink result;
    Json ordered=Json::array();
    for(const auto& object:objects)ordered.push_back(native_incremental_object_key(path(object)));
    const auto archive=path(cc.native_sdk_discovery.at("components").at("libraries").at("path").get<string>());
    auto runtime=native_incremental_content(archive);
    if(!runtime)fail("incremental","missing installed Native SDK runtime content");
    result.inputs=Json::array({*runtime});
    result.action={{"kind",kind},{"output",name},{"objects",ordered},
                   {"runtime",*runtime},{"linker","cxclinker"}};
    const bool system=native_sdk_selected(cc.native_sdk_discovery.at("selectedComponents").get<Strings>(),"system");
    if(system) {
        const auto systemArchive=path(cc.native_sdk_discovery.at("components").at("system").at("archive").get<string>());
        auto identity=native_incremental_content(systemArchive);
        if(!identity)fail("incremental","missing selected Native system runtime content");
        result.inputs.push_back(*identity);
        result.action["systemRuntime"]=*identity;
    }
    const bool network=native_sdk_selected(cc.native_sdk_discovery.at("selectedComponents").get<Strings>(),"network");
    if(network) {
        const auto archive=path(cc.native_sdk_discovery.at("components").at("network").at("archive").get<string>());
        auto identity=native_incremental_content(archive);
        if(!identity)fail("incremental","missing selected Native network runtime content");
        result.inputs.push_back(*identity);
        result.action["networkRuntime"]=*identity;
    }
    if(!force) {
        auto hit=cache.match("link",result.action);
        if(hit && hit->outputs.size()==1 && hit->outputs.contains("app")) {
            try {
                const auto candidate=hit->outputs.at("app");
                auto proof=native_link_report(hit->proof.at("nativeLink").dump(),fs::file_size(candidate),cc.native_sdk_discovery);
                if(proof && hit->proof.at("inputs")==objects.size()) {
                    result.app=candidate;result.details=hit->proof;
                    result.details["status"]="reused";result.details["microseconds"]=0;
                    result.details["reuseValidationUs"]=std::chrono::duration_cast<std::chrono::microseconds>(
                        std::chrono::steady_clock::now()-started).count();
                    result.hit=std::move(hit);return result;
                }
            }catch(const std::exception&){}
        }
    }
    result.app=tx.product(name);
    result.args=objects;cc.runtime_flags(result.args);
    result.args.insert(result.args.end(),{"--linker=cxclinker",native_sdk_sysroot_argument(cc.native_sdk_discovery),
        "-o",u8(result.app)+".pending"});
    if(system)native_sdk_append_system(result.args,cc.native_sdk_discovery);
    if(network)native_sdk_append_runtime(result.args,cc.native_sdk_discovery,"network");
    auto linked=link_product(plan.root,cc,opt,"",result.app,cc.exe,result.args,objects,kind,{});
    if(linked.status!="linked")fail("incremental","current Native link did not produce a verified executable");
    result.linked=true;result.details=std::move(linked.details);
    return result;
}
inline void native_incremental_require_current_link(NativeIncrementalCache& cache,const NativeIncrementalLink& linked,
                                                   const Strings& objects) {
    if(!cache.inputs_current(linked.inputs,{}))
        fail("incremental","Native SDK runtime changed during the current link");
    Json current=Json::array();
    for(const auto& object:objects)current.push_back(native_incremental_object_key(path(object)));
    if(current!=linked.action.at("objects"))
        fail("incremental","Native object content changed during the current link");
}
inline bool native_incremental_record_link(NativeIncrementalCache& cache,const NativeIncrementalLink& linked,const Path& published) {
    if(linked.hit){cache.remember("link",*linked.hit);return true;}
    return cache.record("link",linked.action,linked.inputs,{},{{"app",published}},linked.details);
}
inline Json native_incremental_work(const string& scope,std::size_t actions,std::size_t compiled,std::size_t reused,
                                    bool linked,std::size_t batches,bool saved) {
    return {{"schema","cx-native-incremental/1"},{"scope",scope},{"compilerActions",actions},
        {"compiledUnits",compiled},{"reusedUnits",reused},{"linkActions",linked?1:0},
        {"reusedLink",!linked},{"batchActions",batches},{"receiptSaved",saved}};
}
} // namespace cx
