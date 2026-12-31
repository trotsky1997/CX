// SPDX-License-Identifier: Apache-2.0
#pragma once
#include "diagnostic.hpp"
#include "native_declaration_impact.hpp"
#include "native_definition_impact.hpp"
#include "native_incremental_execution.hpp"
#include "native_lowered_impact.hpp"
#include "native_named_graph.hpp"
#include "native_ordinary_archive.hpp"
#include "native_ordinary_module_graph.hpp"
#include "parallel.hpp"

namespace cx {

// One restricted ordinary bootstrap, selected explicitly by --bootstrap-stage.
// Readiness comes from PackageSchedule. Each named interface is a real TU and
// each dependency is a static archive with deterministic member order.
class NativeOrdinaryExecution {
    struct Unit {
        string id;
        Json action,proof,impact;
        std::map<string,Path> files;
        std::optional<NativeIncrementalHit> hit;
        const Path& object()const {return files.at("object");}
    };
    struct Package {
        std::vector<Unit> units;
        Path archive;
        Json action;
        std::optional<NativeIncrementalHit> hit;
    };
    const Plan& plan;
    const Compiler& cc;
    const Options& opt;
    NativeDagTransaction& tx;
    const Node& root;
    NativeOrdinaryAbi abi;
    NativeIncrementalCache cache;
    Options ordinary;
    bool force;
    NativeOrdinaryModuleGraph graph;
    std::map<string,std::size_t> indices;
    std::vector<Package> products;
    Strings order,operands;
    std::map<string,Path> providers;
    std::mutex provider_mutex;
    NativeIncrementalLink linked;
    static std::vector<Path> roots(const Plan& plan,const Compiler& cc,const NativeOrdinaryAbi& abi) {
        auto result=native_incremental_input_roots(plan,cc);
        result.insert(result.end(),abi.roots.begin(),abi.roots.end());
        return result;
    }
    Path directory(const Node& node)const {
        const auto dir=node.cfg.at("native").value("directory",string("."));
        return dir=="."?plan.root:local(plan.root,dir,"Native DAG compile directory");
    }
    Json action_for(const Node& node,const Path& source,const Path& cwd,const Strings& args)const {
        Json action={{"mode","ordinary-native"},{"package",node.id},{"source",u8(source)},
                {"directory",u8(cwd)},{"edition",node.cfg.at("cpp")},{"arguments",args},
                {"evidence","native-sidecar-v1"}};
        if(opt.impact_facts) action["definitionScope"]="ordinary-scalar-functions-v1";
        return action;
    }
    static string digest(const Path& file) {
        const auto identity=native_incremental_content(file);
        if(!identity)fail("incremental","cannot read actual bootstrap artifact "+u8(file));
        return identity->at("digest").get<string>();
    }
    static void module_proof(const NativeOrdinaryModuleUnit& item,const Path& source,int edition,
                             const std::map<string,Path>& files) {
        if(item.module.empty() && item.imports.empty())return;
        (void)verify_native_ordinary_module(item.module,edition,source,files.at("object"),
            item.module.empty()?Path{}:files.at("bmi"),files.at("moduleReport"),files.at("dependencies"),item.imports);
    }
    bool observe_definitions(const NativeOrdinaryModuleUnit& item,const Path& source) const {
        // Providers and Cpp2 retain their own proof routes. They must never
        // borrow a definition-level decision from an ordinary C++ source.
        return opt.impact_facts && item.module.empty() && item.imports.empty() && !native_cpp2_source(source);
    }
    bool reuse(Unit& unit,const NativeOrdinaryModuleUnit& item,const Path& source,int edition) {
        if(force)return false;
        auto hit=cache.match(unit.id,unit.action);
        if(!hit || !hit->verified)return false;
        try {
            const auto& proof=hit->proof;
            if(proof.at("source")!=u8(source) || proof.at("package")!=unit.action.at("package") ||
               proof.at("mode")!="ordinary-native" || proof.at("moduleScan")!=item.scan ||
               !native_incremental_tu_binding(*hit->verified,hit->outputs.at("object"),
                   proof.at("objectBytes").get<std::uint64_t>(),"ordinary-native"))return false;
            if(hit->outputs.contains("impact")!=observe_definitions(item,source))return false;
            if(hit->outputs.contains("impact")) {
                auto expected=hit->outputs.at("object");
                expected.replace_extension(".impact.json");
                if(expected!=hit->outputs.at("impact"))return false;
            }
            module_proof(item,source,edition,hit->outputs);
            unit.files=hit->outputs;
            unit.proof=proof;
            hit->verified.reset();
            unit.hit=std::move(hit);
            return true;
        }catch(const std::exception&) {return false;}
    }
    void compile(std::size_t index,std::size_t serial,NativeOrdinaryModuleUnit item) {
        const auto& node=plan.nodes.at(plan.order.at(index));
        auto& unit=products.at(index).units.at(serial);
        const auto source=local(plan.root,item.relative,"Native DAG source");
        const auto cwd=directory(node);
        const int edition=node.cfg.at("cpp").get<int>();
        auto args=native_dag_compile_arguments(plan,node,opt,cc,source,Path("object.o"),false,abi.includes);
        args.resize(args.size()-2);
        unit.id="tu/"+node.id+"/"+item.relative;
        unit.action=action_for(node,source,cwd,args);
        if(!item.imports.empty()) {
            Json inputs=Json::array();
            for(auto& edge:item.imports) {
                {
                    std::scoped_lock held(provider_mutex);
                    if(!providers.contains(edge.name))fail("module","provider was not built before "+edge.name);
                    edge.bmi=providers.at(edge.name);
                }
                inputs.push_back({{"name",edge.name},{"reexport",edge.reexport},{"sha256",digest(edge.bmi)}});
            }
            unit.action["moduleInputs"]=std::move(inputs);
        }
        if(!reuse(unit,item,source,edition)) {
            const auto prefix="package-"+std::to_string(index)+"-"+std::to_string(serial);
            auto& files=unit.files;
            files["object"]=tx.product(prefix+".o");
            files["dependencies"]=tx.product(prefix+".dependencies.json");
            files["diagnostics"]=tx.product(prefix+".diagnostics.json");
            const bool observe=observe_definitions(item,source);
            if(observe)files["impact"]=tx.product(prefix+".impact.json");
            if(!item.module.empty() || !item.imports.empty()) {
                if(!item.module.empty())files["bmi"]=tx.product(prefix+".bmi");
                files["moduleReport"]=tx.product(prefix+".module.json");
                append_native_ordinary_module_args(args,item.module,item.module.empty()?Path{}:files.at("bmi"),
                    files.at("moduleReport"),item.imports);
            }
            args.insert(args.end(),{"-o",u8(unit.object()),"--dependency-facts="+u8(files.at("dependencies"))});
            Json diagnostics,facts;
            const auto before=std::chrono::steady_clock::now();
            // The shared options are immutable across scheduler workers.
            const auto invoke=[&](const Options& flags) {
                compile_source(cc,plan.root,cwd,source,args,"compiling Native package "+node.id,
                               diagnostics,flags,nullptr,&facts);
            };
            if(opt.impact_facts&&!observe) {
                auto fallback=ordinary;
                fallback.impact_facts=false;
                invoke(fallback);
            } else invoke(ordinary);
            const auto elapsed=std::chrono::duration_cast<std::chrono::microseconds>(
                std::chrono::steady_clock::now()-before).count();
            const auto bytes=require_native_dag_object(unit.object());
            if(native_dag_regular_bytes(files.at("dependencies"))>8*1024*1024)
                fail("incremental","Native dependency sidecar exceeds its bounded extent");
            const auto raw=read(files.at("dependencies"));
            const auto deps=native_tu_dependency_report(raw,source,edition);
            if(!deps || !native_incremental_tu_binding(*deps,unit.object(),bytes,"ordinary-native") ||
               !deps->report.at("complete").get<bool>() || !cache.observe(*deps))
                fail("incremental","incomplete or changed Native TU inputs: "+item.relative);
            module_proof(item,source,edition,files);
            if(!facts.contains("diagnosticFacts") || facts.at("diagnosticFacts").at("accepted")!=true)
                fail("diagnostic-facts","missing accepted diagnostic report for "+item.relative);
            unit.proof={{"package",node.id},{"source",u8(source)},{"stagedObject",u8(unit.object())},
                        {"objectBytes",bytes},{"mode","ordinary-native"},{"microseconds",elapsed},
                        {"objectSha256",digest(unit.object())},{"dependencySha256",hash(raw)},
                        {"diagnosticSha256",digest(files.at("diagnostics"))},{"cacheable",deps->cacheable},
                        {"moduleScan",item.scan}};
            if(observe) {
                if(!facts.contains("impactFacts"))fail("impact-facts","missing accepted report for "+item.relative);
                unit.proof["impactSha256"]=digest(files.at("impact"));
                std::optional<Json> previous;
                if(auto history=cache.previous_impact(unit.id,unit.action))
                    previous=native_impact_facts(*history,cwd,source,edition);
                const auto& current=facts.at("impactFacts");
                unit.impact=definition_impact::compare(current,previous);
                unit.impact["work"]=current.at("work");
                if(unit.impact.at("scope")=="translation-unit"&&current.contains("declarationObservations"))
                    unit.impact["observedChanges"]=definition_impact::declarations(current,previous);
                // Report code generation separately, even where the semantic
                // walk hit its budget. These observations never grant reuse.
                if(current.contains("loweredDefinitions")) {
                    auto changes=definition_impact::lowered(current,previous);
                    if(changes.at("reason")=="invalid-lowered-definitions" &&
                       changes.value("side",string("current"))=="current")
                        fail("impact-facts","invalid lowered definitions for "+item.relative);
                    const auto& definitions=current.at("loweredDefinitions").at("functions");
                    changes["observedDefinitions"]=definitions.size();
                    unit.impact["loweredChanges"]=std::move(changes);
                }
            } else if(opt.impact_facts) {
                unit.impact=definition_impact::full("separate-frontend-or-module");
                if(!item.module.empty())unit.impact["providedModule"]=item.module;
                if(unit.action.contains("moduleInputs"))unit.impact["moduleInputs"]=unit.action.at("moduleInputs");
            }
            if(!item.module.empty())unit.proof["module"]=item.module;
            if(diagnostics.is_array()&&!diagnostics.empty())unit.proof["diagnostics"]=std::move(diagnostics);
            if(native_cpp2_source(source)) {
                const auto extent=native_cpp2_source_extent(source);
                if(!extent || !facts.contains("nativeCpp2") ||
                   !native_cpp2_fact_matches(facts.at("nativeCpp2"),cwd,source,unit.object(),
                       edition,false,*extent,bytes) || !native_cpp2_dependency_matches(deps->report,source,*extent))
                    fail("cpp2","contradictory Cpp2 evidence during the ordinary bootstrap");
                unit.proof["nativeCpp2"]=facts.at("nativeCpp2");
            }
        }
        if(!item.module.empty()) {
            std::scoped_lock held(provider_mutex);
            if(!providers.emplace(item.module,unit.files.at("bmi")).second)
                fail("module","duplicate ordinary provider "+item.module);
        }
    }
    void archive(std::size_t index,const Node& node) {
        auto& product=products.at(index);
        const auto& cfg=node.cfg.at("native");
        const auto name=cfg.value("outputDev",cfg.value("output","lib"+node.alias+".a"));
        if(!native_dag_leaf(name)||path(name).extension()!=".a")
            fail("dag-archive","invalid static library output for "+node.id);
        Strings objects;
        Json members=Json::array();
        for(const auto& unit:product.units) {
            objects.push_back(u8(unit.object()));
            members.push_back({unit.proof.at("objectBytes"),unit.proof.at("objectSha256")});
        }
        product.action={{"kind","ordinary-archive-v1"},{"package",node.id},{"name",name},{"members",members}};
        if(!force) {
            auto hit=cache.match("archive/"+node.id,product.action);
            if(hit && hit->outputs.size()==1 && hit->outputs.contains("archive") &&
               hit->outputs.at("archive").filename()==path(name) && hit->proof.at("members")==objects.size()) {
                product.archive=hit->outputs.at("archive");
                product.hit=std::move(hit);
                return;
            }
        }
        product.archive=tx.product(name);
        native_ordinary_archive(objects,product.archive);
    }
    void check_material()const {
        cache.require_observations();
        abi.require_current();
        // The final linker consumes package archives, so the root object
        // checks alone cannot detect a changed archive member on disk.
        std::vector<const Unit*> units;
        for(const auto& product:products)for(const auto& u:product.units)units.push_back(&u);
        const auto verify=[&](std::size_t i) {
            const auto& u=*units[i];
            if(digest(u.object())!=u.proof.at("objectSha256").get_ref<const string&>() ||
               digest(u.files.at("dependencies"))!=u.proof.at("dependencySha256").get_ref<const string&>() ||
               digest(u.files.at("diagnostics"))!=u.proof.at("diagnosticSha256").get_ref<const string&>() ||
               (u.files.contains("impact")&&digest(u.files.at("impact"))!=u.proof.at("impactSha256").get_ref<const string&>()))
                fail("incremental","compiler evidence changed before publication: "+u.id);
        };
        if(units.size()>1 && opt.jobs!=1)parallel_for(units.size(),opt.jobs,verify);
        else for(std::size_t i=0;i<units.size();++i)verify(i);
    }
public:
    NativeOrdinaryExecution(const Plan& p,const Compiler& driver,const Options& options,NativeDagTransaction& t)
        :plan(p),cc(driver),opt(options),tx(t),root(p.nodes.at(p.roots.front())),
         abi(native_ordinary_abi(p,options)),
         cache(p.root,t.directory().parent_path(),native_incremental_context(p,driver,options,"S40-ordinary"),
               roots(p,driver,abi)),ordinary(options),force(options.force||options.diagnostic_facts),
         products(p.order.size()),order(named_native_link_order(p,root)) {
        if(!abi.selected() || !native_cxc_sdk(cc))fail("dag","missing Native bootstrap selection");
        if(opt.impact_facts && cc.native_sdk_discovery.at("capabilities").value("impactFactsScope",string{})!="ordinary-tu-v1")
            fail("impact-facts","--impact requires CXC ordinary-tu-v1 support");
        ordinary.compiler="native-ordinary";
        ordinary.diagnostic_facts=true;
        std::set<string> names;
        for(std::size_t i=0;i<plan.order.size();++i) {
            const auto& node=plan.nodes.at(plan.order[i]);
            if(installed_cps(node))fail("dag","ordinary bootstrap requires authored source packages");
            indices.emplace(node.id,i);
            const auto& cfg=node.cfg.at("native");
            const auto output=cfg.value("outputDev",cfg.value("output","lib"+node.alias+".a"));
            if(!names.insert(output).second)fail("dag","duplicate Native package output "+output);
        }
        auto previous=[&](const Node& node,const string& relative,const Strings& args)->std::optional<Json> {
            if(force)return {};
            const auto source=local(plan.root,relative,"Native DAG source");
            return cache.previous_scan("tu/"+node.id+"/"+relative,action_for(node,source,directory(node),args));
        };
        graph=native_ordinary_module_graph(plan,cc,opt,false,abi.includes,previous);
    }
    void run(std::size_t index,const string& name,const string& kind) {
        if(index==products.size()) {
            cache.require_observations();
            for(const auto& u:products.at(indices.at(root.id)).units)operands.push_back(u8(u.object()));
            for(const auto& id:order)operands.push_back(u8(products.at(indices.at(id)).archive));
            linked=native_incremental_link(cache,plan,cc,opt,operands,tx,name,kind,force,&abi);
            const auto& proof=linked.details.at("nativeLink").at("proof");
            std::uint64_t decoded=proof.at("sdkRuntimeMembersDecoded").get<std::uint64_t>();
            for(const auto& id:order)decoded+=products.at(indices.at(id)).units.size();
            if(proof.at("archiveInputs").get<std::uint64_t>()<order.size()+1 ||
               proof.at("archiveMembersDecoded").get<std::uint64_t>()<decoded)
                fail("link","missing ordinary package archive decoding evidence");
            return;
        }
        const auto& node=plan.nodes.at(plan.order.at(index));
        const auto& units=graph.at(node.id);
        auto& product=products.at(index);
        const auto declared=native_sources(node.cfg.at("native"),opt.release).get<Strings>();
        if(declared.size()!=units.size())fail("dag","module scan changed the source selection");
        product.units.resize(declared.size());
        std::map<string,std::size_t> slot;
        for(std::size_t i=0;i<declared.size();++i)slot.emplace(declared[i],i);
        // Interface order is topological. Direct objects and archive members
        // remain in the authored source order irrespective of completion time.
        std::vector<std::size_t> ordinary_units;
        for(std::size_t i=0;i<units.size();++i) {
            const auto& item=units[i];
            if(!item.module.empty())compile(index,slot.at(item.relative),item);
            else ordinary_units.push_back(i);
        }
        auto build=[&](std::size_t i) {
            const auto& item=units[ordinary_units[i]];
            compile(index,slot.at(item.relative),item);
        };
        // The executable root runs only after every package predecessor has
        // finished. Share its otherwise idle budget across independent TUs.
        if(node.id==root.id && ordinary_units.size()>1 && opt.jobs!=1)
            parallel_for(ordinary_units.size(),opt.jobs,build);
        else for(std::size_t i=0;i<ordinary_units.size();++i)build(i);
        if(node.id!=root.id)archive(index,node);
    }
    Json publish(const Json& action_graph,Json schedule) {
        if(schedule.at("status")!="succeeded" || linked.details.empty())
            fail("dag","Native bootstrap did not complete the package graph");
        check_material();
        native_incremental_require_current_link(cache,linked,operands,opt.jobs);
        std::size_t compiled=0,reused=0,archives=0;
        for(const auto& package:products) {
            if(!package.archive.empty()&&!package.hit)++archives;
            for(const auto& u:package.units)u.hit?++reused:++compiled;
        }
        if(compiled || archives || linked.linked)tx.commit();
        const auto executable=linked.linked?tx.published(linked.app):linked.app;
        Json units=Json::array(),objects=Json::object(),libraries=Json::object();
        Json changed=Json::array(),checks=Json::array(),hits=Json::array();
        bool saved=true;
        for(std::size_t i=0;i<products.size();++i) {
            const auto& id=plan.order.at(i);
            auto& package=products[i];
            auto& paths=objects[id]=Json::array();
            for(auto& u:package.units) {
                if(u.hit) {
                    cache.remember(u.id,*u.hit);
                    if(opt.impact_facts)hits.push_back(u.id);
                    u.proof["microseconds"]=0;
                } else {
                    for(auto& [role,file]:u.files)file=tx.published(file);
                    if(u.proof.at("cacheable")==true)
                        saved=cache.record(u.id,u.action,Json::array(),{},u.files,u.proof)&&saved;
                    else saved=false;
                }
                u.proof["state"]=u.hit?"reused":"compiled";
                u.proof["object"]=u8(u.object());
                u.proof["dependencyReport"]=u8(u.files.at("dependencies"));
                u.proof["diagnosticReport"]=u8(u.files.at("diagnostics"));
                if(u.files.contains("impact"))u.proof["impactReport"]=u8(u.files.at("impact"));
                if(opt.impact_facts&&!u.hit) {
                    changed.push_back(u.id);
                    u.impact["unit"]=u.id;
                    u.impact["action"]=opt.force?"explicit-rebuild":"input-or-context-miss";
                    checks.push_back(std::move(u.impact));
                }
                for(const auto* role:{"moduleReport","bmi"})
                    if(u.files.contains(role))u.proof[role]=u8(u.files.at(role));
                paths.push_back(u8(u.object()));
                units.push_back(std::move(u.proof));
            }
            if(!package.archive.empty()) {
                if(package.hit)cache.remember("archive/"+id,*package.hit);
                else {
                    package.archive=tx.published(package.archive);
                    saved=cache.record("archive/"+id,package.action,Json::array(),{},{{"archive",package.archive}},
                                       Json{{"members",package.units.size()}})&&saved;
                }
                libraries[id]=u8(package.archive);
            }
        }
        saved=native_incremental_record_link(cache,linked,executable)&&saved;
        saved=saved&&cache.commit();
        auto incremental=native_incremental_work("ordinary-native",compiled,compiled,reused,linked.linked,0,saved);
        incremental["archiveActions"]=archives;
        incremental["cacheWork"]=cache.work();
        Json data={{"schema",1},{"compiler",cc.data()},{"plan",plan.data()},
                   {"status",linked.linked?"linked":"reused"},{"nativePackageMode","ordinary-native"},
                   {"bootstrapStage","S40"},{"deferredSafety",abi.deferred},{"abiInputs",abi.inputs},
                   {"compiled",compiled},{"cached",reused},{"nativeSchedule",std::move(schedule)},
                   {"packageActionGraph",action_graph},{"orderedLibraries",order},{"packageArchives",std::move(libraries)},
                   {"packageObjects",std::move(objects)},{"units",std::move(units)},
                   {"outputs",{{root.id,u8(executable)}}},{"linkDetails",{{root.id,linked.details}}},
                   {"links",linked.linked?Json{{root.id,linked.args}}:Json::object()},
                   {"incremental",std::move(incremental)}};
        if(opt.impact_facts) {
            // Recompilation is TU-granular. A call graph explains effects,
            // never authorizes skipping an actual compiler action or test.
            Json links=Json::array(),tests=Json::array();
            if(linked.linked)links.push_back(root.id);
            if(opt.command=="test")tests.push_back(root.id);
            data["impact"]={{"schema","cx.native-impact.v1"},{"checkPlan",std::move(checks)},
                {"compiledUnits",std::move(changed)},{"reusedUnits",reused},
                {"reusedUnitIds",std::move(hits)},{"unitReuse","verified-action-inputs-and-outputs"},
                {"linkReason",linked.linked?(force?"explicit-rebuild":"link-input-or-output-miss"):"verified-link-inputs-and-output"},
                {"linkedTargets",std::move(links)},{"requestedTests",std::move(tests)},
                {"testSelection",opt.command=="test"?"requested-root":"not-requested"},
                {"executionGranularity","translation-unit"}};
        }
        return data;
    }
};
} // namespace cx
