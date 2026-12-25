// SPDX-License-Identifier: Apache-2.0
#include "cmake_frontend.hpp"
#include <cassert>
#include <chrono>
using namespace cx;
using namespace cx::migration;
using namespace cx::migration::cmake;
int main() {
    const auto root=fs::temp_directory_path()/path("cx-source-scalar-policy-"+std::to_string(std::chrono::steady_clock::now().time_since_epoch().count()));
    assert(fs::create_directory(root));struct Cleanup{Path root;~Cleanup(){std::error_code e;fs::remove_all(root,e);}} cleanup{root};
    write(root/"helper.c","int helper(){return 1;}\n");write(root/"skip.cpp","not C++\n");
    assert(fs::create_directory(root/"child"));
    Options opt;opt.arg="cmake";Context ctx(root,opt);cx::migration::cmake::Project project(ctx,"Debug");
    auto& sc=project.top;Location at{"CMakeLists.txt",3,1},latest{"CMakeLists.txt",7,1};
    assert(project.targets(sc,"set_source_files_properties",{"helper.c","PROPERTIES","LANGUAGE","C"},at));
    assert(project.targets(sc,"set_property",{"SOURCE","helper.c","PROPERTY","LANGUAGE","CXX"},latest));
    assert(project.targets(sc,"set_property",{"SOURCE","skip.cpp","PROPERTY","HEADER_FILE_ONLY","ON"},at));
    assert(project.targets(sc,"set_source_files_properties",{"skip.cpp","PROPERTIES","HEADER_FILE_ONLY","OFF"},latest));
    const auto& lang=project.perFile.at("helper.c").get("LANGUAGE");
    const auto& header=project.perFile.at("skip.cpp").get("HEADER_FILE_ONLY");
    assert(lang.size()==1 && lang.front().value=="CXX" && lang.front().at.line==7);
    assert(header.size()==1 && header.front().value=="OFF" && header.front().at.line==7);
    for(const Strings invalid : {Strings{"SOURCE","helper.c","APPEND","PROPERTY","LANGUAGE","C"},Strings{"SOURCE","helper.c","PROPERTY","LANGUAGE","CUDA"},Strings{"SOURCE","skip.cpp","APPEND","PROPERTY","HEADER_FILE_ONLY","ON"},Strings{"SOURCE","skip.cpp","PROPERTY","HEADER_FILE_ONLY","ON;OFF"}}){
        try{(void)project.targets(sc,"set_property",invalid,latest);assert(false);}
        catch(const internal::Failure& e){assert(e.code=="migration-property");}
    }
    Scope child=sc;child.dir=root/"child";
    try{(void)project.targets(child,"set_property",{"SOURCE","../helper.c","PROPERTY","LANGUAGE","C"},latest);assert(false);}
    catch(const internal::Failure& e){assert(e.code=="migration-property");}
    assert(project.targets(sc,"set_source_files_properties",{"helper.c","PROPERTIES","LANGUAGE",""},latest));
    assert(project.perFile.at("helper.c").get("LANGUAGE").empty());
}
