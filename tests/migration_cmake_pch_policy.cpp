// SPDX-License-Identifier: Apache-2.0
#include "cmake_frontend.hpp"
#include <cassert>
#include <chrono>
using namespace cx;
using namespace cx::migration;
using namespace cx::migration::cmake;
int main() {
    const auto root=fs::temp_directory_path()/path("cx-migration-pch-policy-"+std::to_string(std::chrono::steady_clock::now().time_since_epoch().count()));
    assert(fs::create_directory(root));struct Cleanup{Path root;~Cleanup(){std::error_code e;fs::remove_all(root,e);}} cleanup{root};
    for(auto file:{"a.cpp","b.cpp","c.cpp"}) write(root/file,"int f(){return 0;}\n");
    write(root/"pch.hpp","#pragma once\n");
    Options opt;opt.arg="cmake";Context ctx(root,opt);
    cx::migration::cmake::Project project(ctx,"Debug");auto& sc=project.top;
    Location at{"CMakeLists.txt",5,1},later{"CMakeLists.txt",9,1};
    sc.put("CMAKE_DISABLE_PRECOMPILE_HEADERS","ON");
    assert(project.targets(sc,"add_library",{"core","STATIC","a.cpp","b.cpp","c.cpp"},at));
    assert(project.targets(sc,"target_precompile_headers",{"core","PRIVATE","pch.hpp"},at));
    assert(project.targets(sc,"set_target_properties",{"core","PROPERTIES","DISABLE_PRECOMPILE_HEADERS","OFF"},later));
    assert(project.targets(sc,"set_source_files_properties",{"b.cpp","PROPERTIES","SKIP_PRECOMPILE_HEADERS","ON"},at));
    assert(project.targets(sc,"set_property",{"SOURCE","c.cpp","PROPERTY","SKIP_PRECOMPILE_HEADERS","ON"},at));
    assert(project.targets(sc,"set_property",{"SOURCE","c.cpp","PROPERTY","SKIP_PRECOMPILE_HEADERS","OFF"},later));
    try { (void)project.targets(sc,"set_property",{"SOURCE","b.cpp","APPEND","PROPERTY","SKIP_PRECOMPILE_HEADERS","OFF"},later);assert(false); }
    catch(const internal::Failure& e){assert(e.code=="migration-property");}
    assert(project.targets(sc,"add_library",{"disabled","STATIC","a.cpp"},at));
    assert(project.targets(sc,"target_precompile_headers",{"disabled","PRIVATE","pch.hpp"},at));
    assert(project.targets(sc,"set_property",{"TARGET","disabled","PROPERTY","DISABLE_PRECOMPILE_HEADERS","ON"},later));
    try {(void)project.targets(sc,"set_property",{"TARGET","core","PROPERTY","INTERFACE_DISABLE_PRECOMPILE_HEADERS","ON"},later);assert(false);}
    catch(const internal::Failure& e){assert(e.code=="migration-property");}
    auto graph=project.lower_graph();
    const auto& disabled=graph.targets.at("disabled");
    assert(!disabled.config().at("native").contains("precompile"));
    assert(disabled.auxiliary.empty() && disabled.provenance.at(0).at("source")=="target-property");
    assert(disabled.provenance.at(0).at("origin").at("line")==9);
    const auto& target=graph.targets.at("core");
    assert(target.precompile_headers==Strings({"pch.hpp"}));
    assert(target.precompile_excluded_sources==Strings({"b.cpp"}));
    auto native=target.config().at("native");
    assert(native.at("sources")==Json::array({"a.cpp","b.cpp","c.cpp"}));
    assert(native.at("precompile").at("exclude")==Json::array({"b.cpp"}));
    auto bad=target;
    for(const Strings invalid : {Strings{"absent.cpp"},Strings{"b.cpp","b.cpp"}}) {
        bad.precompile_excluded_sources=invalid;
        try{(void)bad.config();assert(false);}
        catch(const internal::Failure& e){assert(e.code=="migration-precompile");}
    }
    bad=target;bad.precompile_headers.clear();
    try{(void)bad.config();assert(false);}
    catch(const internal::Failure& e){assert(e.code=="migration-precompile");}
}
