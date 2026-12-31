// SPDX-License-Identifier: Apache-2.0
#pragma once
#include "native_incremental_cache.hpp"
#include "native_package_dag.hpp"
#include "native_runtime_component_contract.hpp"

namespace cx {

// An explicit Linux target closure, selected by the bootstrap command.
// Never infer the C library or an include directory from the build host.
struct NativeOrdinaryAbi {
    Path manifest,runtime;
    Strings includes,libraries;
    std::vector<Path> roots;
    Json inputs=Json::array(),flags=Json::array(),deferred=Json::object();
    bool selected() const { return !manifest.empty(); }
    void require_current() const {
        for (const auto& expected:inputs) {
            const auto actual=native_incremental_content(path(expected.at("path").get<string>()));
            if (!actual || *actual!=expected)fail("dag","a selected target ABI input changed while building");
        }
    }
    void append(Strings& args) const {
        if (!selected())return;
        args.insert(args.end(),{"--target=linux","-ffreestanding","--sdk-component=freestanding-runtime",
            "--native-library-path="+u8(runtime)});
        for (const auto& lib:libraries)args.push_back("--native-shared-library="+lib);
    }
    bool matches(const Json& proof) const {
        if (!selected())return !proof.contains("sharedLibraries") && !proof.contains("sharedImports");
        try {
            const auto& providers=proof.at("sharedLibraries");
            const auto& imports=proof.at("sharedImports");
            if (!providers.is_array() || providers.size()!=libraries.size() || !imports.is_array() ||
                proof.at("sharedRuntimePath")!=u8(runtime) || proof.at("sharedReadback")!=true)return false;
            std::set<string> names;
            for (size_t i=0;i<libraries.size();++i) {
                const auto& info=providers.at(i);
                const auto& identity=inputs.at(i+1);
                const auto soname=info.at("soname").get<string>();
                if (!native_dag_leaf(soname) || !names.insert(soname).second ||
                    info.at("path")!=libraries[i] || info.at("bytes")!=identity.at("bytes") ||
                    info.at("sha256")!=identity.at("digest") ||
                    !info.at("exports").is_number_unsigned() || info.at("exports")==0)return false;
                const auto loaded=soname=="libc.so.6"?path(libraries[i]):runtime/path(soname);
                const auto actual=native_incremental_content(loaded);
                if (!actual || actual->at("digest")!=identity.at("digest"))return false;
            }
            bool start=false,finish=false;
            std::set<string> symbols;
            for (const auto& fn:imports) {
                if (!fn.at("provider").is_number_unsigned() || !fn.at("version").is_string())return false;
                const auto p=fn.at("provider").get<uint64_t>();
                const auto symbol=fn.at("name").get<string>();
                if (p>=libraries.size() || symbol.empty() || !symbols.insert(symbol).second)return false;
                if (providers.at(p).at("soname")=="libc.so.6") {
                    start|=symbol=="__libc_start_main";
                    finish|=symbol=="exit";
                }
            }
            return start && finish;
        } catch (const Json::exception&) {return false;}
    }
};

inline NativeOrdinaryAbi native_ordinary_abi(const Plan& plan,const Options& opt) {
    NativeOrdinaryAbi abi;
    if (!native_bootstrap_dag(opt))return abi;
    const auto canonical=[](const Path& p,bool directory) {
        std::error_code ec;
        if (!p.is_absolute() || p!=p.lexically_normal() || fs::canonical(p,ec)!=p || ec ||
            p==p.root_path() || (directory?!fs::is_directory(p):!fs::is_regular_file(p)))
            fail("dag","expected a canonical absolute target ABI path: "+u8(p));
    };
    const auto track=[&](const Path& p) {
        canonical(p,false);
        auto identity=native_incremental_content(p);
        if (!identity || !identity->at("bytes").get<uint64_t>())
            fail("dag","cannot bind a physical target ABI input: "+u8(p));
        abi.inputs.push_back(std::move(*identity));
    };
    abi.manifest=path(env("CX_NATIVE_ABI_FILE"));
    if(abi.manifest.empty())fail("dag","--bootstrap-stage "+opt.bootstrap_stage+" requires CX_NATIVE_ABI_FILE");
    canonical(abi.manifest,false);
    if(fs::file_size(abi.manifest)>65536)fail("dag","target ABI descriptor exceeds 64 KiB");
    track(abi.manifest);
    const auto doc=native_incremental_json(read(abi.manifest),65536);
    if (!doc || doc->size()!=5 || doc->value("schema",string{})!="cx.native-linux-abi.v1" ||
        doc->value("target",string{})!=plan.target.id || !doc->contains("runtimeDirectory") ||
        !doc->contains("includeDirectories") || !doc->at("includeDirectories").is_array() ||
        doc->at("includeDirectories").size()>32 || !doc->contains("libraries") ||
        !doc->at("libraries").is_object() || doc->at("libraries").size()>32)
        fail("dag","invalid target ABI descriptor");
    abi.runtime=path(doc->at("runtimeDirectory").get<string>());
    canonical(abi.runtime,true);
    for (const auto& directory:doc->at("includeDirectories")) {
        const auto dir=path(directory.get<string>());
        canonical(dir,true);
        if (std::find(abi.roots.begin(),abi.roots.end(),dir)!=abi.roots.end())
            fail("dag","duplicate target include directory");
        abi.roots.push_back(dir);
        abi.includes.push_back(u8(dir));
    }
    std::set<string> names;
    const auto library=[&](const string& name) {
        if (!names.insert(name).second)return;
        const auto& entries=doc->at("libraries");
        if (!native_dag_leaf(name) || !entries.contains(name))
            fail("dag","missing explicit C ABI library "+name);
        const auto file=path(entries.at(name).get<string>());
        track(file);
        const auto leaf=file.filename().string(),base="lib"+name+".so";
        if (leaf!=base && !leaf.starts_with(base+".") &&
            !(name=="yaml" && leaf.starts_with("libyaml-0.so.")))
            fail("dag","library name and ELF provider path disagree for "+name);
        abi.libraries.push_back(u8(file));
    };
    const auto consume=[&](const Json& options) {
        for (const auto& flag:options.value("link",Strings{})) {
            abi.flags.push_back(flag);
            // The selected glibc exports pthread and rt from libc. Required
            // functions still have to resolve and appear in link facts.
            if(flag=="-pthread" || flag=="-lpthread" || flag=="-lrt")continue;
            if(!flag.starts_with("-l") || flag.size()<=2)
                fail("dag","unhandled Native ABI link option "+flag);
            library(flag.substr(2));
        }
    };
    for (const auto& id:plan.order) {
        const auto& cfg=plan.nodes.at(id).cfg;
        if(!cfg.contains("native"))continue;
        const auto& n=cfg.at("native");
        consume(n);
        consume(n.value("target",Json::object()).value(plan.target.id,Json::object()));
        if(native_ordinary_bootstrap(opt) && cfg.contains("safety") && !cfg.at("safety").empty())abi.deferred[id]=cfg.at("safety");
    }
    library("c");
    if(names.size()!=doc->at("libraries").size())
        fail("dag","target ABI descriptor contains unselected providers");
    abi.require_current();
    return abi;
}

} // namespace cx
