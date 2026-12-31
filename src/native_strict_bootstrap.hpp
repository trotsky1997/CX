// SPDX-License-Identifier: Apache-2.0
#pragma once
#include "native_incremental_execution.hpp"
#include "native_ordinary_module_graph.hpp"
#include "native_module_provider.hpp"
#include "native_production_facts.hpp"

namespace cx {

// No ordinary module mapping, grouped proof or cache lookup is admissible
// here. The P1689 scan orders a fresh attempt. It grants no safety facts.
inline void native_strict_unit_options(Strings& args,const NativeOrdinaryModuleUnit& unit,
                                       const Path& dir) {
    if(!unit.imports.empty())
        fail("module","S40strict needs cross-unit Strict import summaries for "+unit.relative);
    if(args.size()<4 || args[args.size()-4]!="-c" || args[args.size()-2]!="-o")
        fail("safety","invalid S40strict compile action");
    for(const auto& arg:args)
        if(arg.starts_with("--strict") || arg.starts_with("--safety-report") ||
           arg.starts_with("--dependency-facts") || arg.starts_with("--diagnostic-facts") ||
           arg.starts_with("--module-") || arg.starts_with("--ordinary-native"))
            fail("safety","conflicting S40strict driver option");
    Strings options={"--strict","--safety-report="+u8(dir/"safety.jsonl"),
        "--dependency-facts="+u8(dir/"dependencies.json"),"--diagnostic-facts="+u8(dir/"diagnostics.json")};
    if(!unit.module.empty())
        options.insert(options.end(),{"--module-provider="+unit.module,
            "--module-bmi="+u8(dir/"unit.bmi"),"--module-facts="+u8(dir/"module.json")});
    args.insert(args.end()-4,options.begin(),options.end());
}

namespace strict_bootstrap_detail {
inline Json strict_identity(const Path& file,string* data=nullptr) {
    auto identity=native_incremental_content(file,data);
    if(!identity)fail("safety","cannot bind S40strict input or artifact "+u8(file));
    return std::move(*identity);
}

inline void compile(const Plan& plan,const Node& node,const Compiler& cc,const Options& opt,
                    const NativeOrdinaryModuleUnit& unit,const Strings& includes,
                    const Path& attempt,NativeIncrementalCache& observations,Json& actions) {
    const auto source=local(plan.root,unit.relative,"S40strict production source");
    const auto relative=node.cfg.at("native").value("directory",string("."));
    const auto cwd=relative=="."?plan.root:local(plan.root,relative,"S40strict working directory");
    const auto dir=attempt/std::to_string(actions.size());
    const auto object=dir/"unit.o";
    auto args=native_dag_compile_arguments(plan,node,opt,cc,source,object,false,includes);
    native_strict_unit_options(args,unit,dir);
    if(!fs::create_directory(dir))fail("safety","cannot exclusively reserve S40strict unit");
    const auto input=strict_identity(source);
    Strings argv={u8(cc.exe)};
    argv.insert(argv.end(),args.begin(),args.end());
    const int edition=node.cfg.at("cpp").get<int>();
    const auto start=std::chrono::steady_clock::now();
    const auto result=run_process(cc.exe,args,cwd);
    const auto elapsed=std::chrono::duration_cast<std::chrono::nanoseconds>(
        std::chrono::steady_clock::now()-start).count();
    actions.push_back({{"id","tu/"+node.id+"/"+unit.relative},{"target",node.id},
        {"source",u8(source)},{"sourceIdentity",input},{"sourceSha256",input.at("digest")},{"object",u8(object)},{"argv",argv},{"cwd",u8(cwd)},
        {"safetyReport",u8(dir/"safety.jsonl")},{"dependencyFacts",u8(dir/"dependencies.json")},
        {"diagnosticFacts",u8(dir/"diagnostics.json")},{"stdout",u8(dir/"stdout")},{"stderr",u8(dir/"stderr")},
        {"exitCode",result.status},{"elapsedNs",elapsed},{"validated",false}});
    auto& row=actions.back();
    if(!unit.module.empty()) {
        row["module"]=unit.module;
        row["moduleFacts"]=u8(dir/"module.json");
        row["bmi"]=u8(dir/"unit.bmi");
    }
    write(dir/"stdout",result.out);
    write(dir/"stderr",result.err);
    row["stdoutSha256"]=hash(result.out);
    row["stderrSha256"]=hash(result.err);
    if(strict_identity(source)!=input)fail("safety","S40strict input changed while compiling "+unit.relative);
    const bool success=result.status==0;
    string safety,diagnostics;
    if(!native_dag_absent(dir/"safety.jsonl"))
        row["safetySha256"]=strict_identity(dir/"safety.jsonl",&safety).at("digest");
    if(!native_dag_absent(dir/"diagnostics.json"))
        row["diagnosticSha256"]=strict_identity(dir/"diagnostics.json",&diagnostics).at("digest");
    const auto proof=native_runtime_strict_evidence(safety,edition);
    const auto diag=native_diagnostic_facts(diagnostics,cwd,source,success);
    if(!success) {
        if(!native_dag_absent(object) || !native_dag_absent(dir/"unit.bmi") ||
           !native_dag_absent(dir/"dependencies.json") || !native_dag_absent(dir/"module.json"))
            fail("safety","rejected S40strict action left a product for "+unit.relative);
        row["validated"]=proof && proof->at("summary").at("accepted")==false && diag.has_value();
        fail("safety","S40strict compiler rejected "+unit.relative+" (exit "+std::to_string(result.status)+
            "), see "+u8(dir/"stderr"));
    }
    const auto size=require_native_dag_object(object);
    row["objectBytes"]=size;
    row["objectSha256"]=strict_identity(object).at("digest");
    string dependencies;
    row["dependencySha256"]=strict_identity(dir/"dependencies.json",&dependencies).at("digest");
    auto deps=native_tu_dependency_report(dependencies,source,edition);
    if(!proof || proof->at("summary").at("accepted")!=true ||
       proof->at("summary").at("objectBytes")!=size || proof->at("summary").at("validatedABI")!=true ||
       proof->at("summary").at("unsafe")!=0 || proof->at("summary").at("errors")!=0 || !diag || !deps ||
       deps->report.at("object")!=u8(object) || !native_incremental_tu_binding(*deps,object,size,"strict") ||
       !deps->cacheable || !observations.observe(*deps))
        fail("safety","incomplete or inconsistent S40strict evidence for "+unit.relative);
    if(!unit.module.empty()) {
        string facts;
        row["moduleSha256"]=strict_identity(dir/"module.json",&facts).at("digest");
        row["bmiSha256"]=strict_identity(dir/"unit.bmi").at("digest");
        if(!native_module_provider_report(facts,unit.module,edition,source,object,dir/"unit.bmi",size,
                                          native_dag_regular_bytes(dir/"unit.bmi")))
            fail("module","inconsistent S40strict provider evidence for "+unit.relative);
    }
    row["validated"]=true;
}
} // namespace strict_bootstrap_detail

// An attempt is an immutable diagnostic directory, never a published
// generation. The selected Linux ABI includes shared libraries. Native
// per-TU safety does not authorize their linkage or a grouped program.
inline int execute_native_strict_bootstrap(const Plan& plan,const Compiler& cc,const Options& opt) {
    if(!native_strict_bootstrap(opt) || !native_cxc_sdk(cc) || !cc.native_sdk_discovery.contains("sysroot"))
        fail("safety","missing S40strict stage or independent Native SDK");
    validate_native_package_dag(plan,opt);
    const auto abi=native_ordinary_abi(plan,opt);
    const auto parent=artifact(plan.root,"native-strict-bootstrap","S40strict attempts");
    const auto attempt=parent/nonce();
    fs::create_directories(parent);
    if(!abi.selected() || fs::canonical(parent)!=artifact_root(plan.root)/"native-strict-bootstrap" ||
       !fs::create_directory(attempt))fail("safety","cannot exclusively reserve S40strict attempt");
    const auto& sdk=cc.native_sdk_discovery;
    const auto driver=strict_bootstrap_detail::strict_identity(cc.exe);
    if(driver.at("digest")!=cc.driver_digest)fail("safety","selected S40strict driver changed");
    const auto graph=native_ordinary_module_graph(plan,cc,opt,false,abi.includes,
        [](const Node&,const string&,const Strings&)->std::optional<Json>{return {};});
    auto roots=native_incremental_input_roots(plan,cc);
    roots.insert(roots.end(),abi.roots.begin(),abi.roots.end());
    // The nonce deliberately makes the observation context unique. No
    // lookup, stage or commit: only physical input and absence barriers.
    NativeIncrementalCache observations(plan.root,parent,{{"stage",opt.bootstrap_stage},{"attempt",u8(attempt)}},roots);
    Json schedule=Json::array(),policies=Json::object();
    for(const auto& id:plan.order) {
        const auto& cfg=plan.nodes.at(id).cfg;
        if(cfg.contains("safety"))policies[id]=cfg.at("safety");
        for(const auto& unit:graph.at(id)) {
            Strings imports;
            for(const auto& item:unit.imports)imports.push_back(item.name);
            schedule.push_back({{"id","tu/"+id+"/"+unit.relative},{"module",unit.module},{"imports",imports},
                                {"moduleScan",unit.scan}});
        }
    }
    Json actions=Json::array();
    try {
        for(const auto& id:plan.order)
            for(const auto& unit:graph.at(id))
                strict_bootstrap_detail::compile(plan,plan.nodes.at(id),cc,opt,unit,abi.includes,
                                                 attempt,observations,actions);
        observations.require_observations();
        if(!abi.libraries.empty())
            fail("safety","no S40strict proof for the selected shared Linux ABI, refusing ordinary linkage");
        fail("safety","S40strict needs a complete cross-unit program proof before linkage");
    } catch(internal::Failure& error) {
        abi.require_current();
        if(strict_bootstrap_detail::strict_identity(cc.exe)!=driver)
            fail("safety","S40strict compiler changed during this attempt");
        const auto file=attempt/"attempt.json";
        const Json report={{"schema","cx.native-strict-bootstrap-attempt.v1"},{"stage",opt.bootstrap_stage},
            {"status","blocked"},{"sourceRoot",u8(plan.root)},{"target",plan.target.id},{"producer",driver},
            {"sysroot",sdk.at("sysroot")},{"sdkComponent","freestanding-runtime"},{"abiInputs",abi.inputs},
            {"requiredSafety",policies},{"planned",schedule.size()},{"attempted",actions.size()},
            {"unattempted",schedule.size()-actions.size()},{"reused",0},{"linked",false},{"reason",error.what()},
            {"schedule",std::move(schedule)},{"actions",std::move(actions)}};
        write(file,report.dump());
        error.evidence={{"nativeStrictBootstrap",strict_bootstrap_detail::strict_identity(file)}};
        throw;
    }
}
} // namespace cx
