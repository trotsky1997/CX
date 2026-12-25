// SPDX-License-Identifier: Apache-2.0
#include "../src/native_named_graph.hpp"
#include <cassert>
#include <iostream>
int main() {
    using namespace cx;
    const Json app={{"kind","app"}}, test={{"kind","test"}}, library={{"kind","static"}};
    assert(named_native_source_allowed(app,"main.cpp2",true));
    assert(named_native_source_allowed(test,"unit.cpp2",true));
    assert(!named_native_source_allowed(app,"main.cpp2",false));
    assert(!named_native_source_allowed(test,"unit.cpp2",false));
    assert(!named_native_source_allowed(library,"library.cpp2",true));
    auto provider=app;
    provider["moduleInterfaces"]["main.cpp2"]="PUBLIC";
    assert(!named_native_source_allowed(provider,"main.cpp2",true));
    assert(named_native_source_allowed(library,"library.cppm",true));
    assert(named_native_source_allowed(library,"source.cpp",false));
    for(const auto file:{"foreign.c","kernel.cu","header.h2"})
        assert(!named_native_source_allowed(app,file,true));
    named_native_cpp2_consumer_scan("","main.cpp2");
    for(const auto module:{"probe.api","probe.api:partition"}){
        bool rejected=false;
        try { named_native_cpp2_consumer_scan(module,"main.cpp2"); }
        catch(const internal::Failure& error){
            rejected=error.code=="module" && string(error.what()).contains(module);
        }
        assert(rejected);
    }
    std::cout<<"named-native Cpp2 executable-only policy and scanner provider rejection passed\n";
}
