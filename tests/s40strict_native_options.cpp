// SPDX-License-Identifier: Apache-2.0
// Build with src/path_conversion.cpp. This checks the production argv builder,
// not compiler acceptance or a bootstrap result.
#include "native_strict_bootstrap.hpp"
#include <cassert>
#include <fstream>
#include <iterator>

int main(int argc,char** argv) {
    using namespace cx;
    Options opt;
    opt.command="build"; opt.offline=true; opt.execution_mode="compile";
    opt.compile_device="cpu"; opt.compiler="cxc"; opt.bootstrap_stage="S40strict";
    assert(native_strict_bootstrap(opt) && !native_ordinary_bootstrap(opt));
    for(auto item:{&Options::typed_facts,&Options::impact_facts,&Options::release,&Options::strict,&Options::verified}) {
        opt.*item=true;
        assert(!native_bootstrap_dag(opt));
        opt.*item=false;
    }
    opt.offline=false;assert(!native_bootstrap_dag(opt));opt.offline=true;
    opt.compile_device="auto";assert(!native_bootstrap_dag(opt));opt.compile_device="cpu";
    opt.compiler="clang";assert(!native_bootstrap_dag(opt));opt.compiler="cxc";
    opt.command="test";assert(!native_bootstrap_dag(opt));opt.command="build";
    opt.execution_mode="ordinary-native";
    assert(!native_bootstrap_dag(opt));
    opt.bootstrap_stage="S40";assert(native_ordinary_bootstrap(opt) && !native_strict_bootstrap(opt));

    const Strings base={"--backend=native","--compile-device=cpu","-c","entry.cpp","-o","A/unit.o"};
    NativeOrdinaryModuleUnit tu;
    tu.relative="entry.cpp";
    auto args=base;
    native_strict_unit_options(args,tu,"A");
    assert((args==Strings{"--backend=native","--compile-device=cpu","--strict","--safety-report=A/safety.jsonl",
        "--dependency-facts=A/dependencies.json","--diagnostic-facts=A/diagnostics.json","-c","entry.cpp","-o","A/unit.o"}));
    auto rejects=[&](Strings command) {
        try {native_strict_unit_options(command,tu,"A");}
        catch(const internal::Failure&) {return true;}
        return false;
    };
    assert(rejects(args));
    for(auto flag:{"--module-ordinary","--ordinary-native","--strict","--safety-report=B",
                   "--dependency-facts=B","--diagnostic-facts=B","--module-map=X"}) {
        auto conflict=base;
        conflict.insert(conflict.begin(),flag);
        assert(rejects(conflict));
    }
    tu.module="demo";
    args=base;
    native_strict_unit_options(args,tu,"A");
    assert(args[6]=="--module-provider=demo" && args[7]=="--module-bmi=A/unit.bmi" &&
           args[8]=="--module-facts=A/module.json");
    tu.imports.push_back({"other",{},true});
    assert(rejects(base));
    tu.module.clear();
    assert(rejects(base));

    // Optional genuine C++29 rejection from an installed Native compiler.
    if(argc==2) {
        std::ifstream input(argv[1],std::ios::binary);
        const string bytes{std::istreambuf_iterator<char>(input),std::istreambuf_iterator<char>()};
        const auto actual=native_runtime_strict_evidence(bytes,29);
        assert(actual && actual->at("summary").at("accepted")==false);
        assert(!native_runtime_strict_report(bytes,29));
        assert(!native_runtime_strict_evidence(bytes,23));
        assert(!native_runtime_strict_evidence(bytes+"\n",29));
    }
}
