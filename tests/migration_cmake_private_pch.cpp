// SPDX-License-Identifier: Apache-2.0
#include "cmake_frontend.hpp"
#include <cassert>
#include <chrono>
using namespace cx;
using namespace cx::migration;
using namespace cx::migration::cmake;
int main() {
    const auto root=fs::temp_directory_path()/path("cx-migration-private-pch-"+std::to_string(std::chrono::steady_clock::now().time_since_epoch().count()));
    assert(fs::create_directory(root));struct Cleanup{Path root;~Cleanup(){std::error_code e;fs::remove_all(root,e);}} cleanup{root};
    write(root/"first.hpp","#pragma once\n");write(root/"main.cpp","int main(){return 0;}\n");
    Options opt;opt.arg="cmake";Context ctx(root,opt);
    cx::migration::cmake::Project project(ctx,"Debug");auto& sc=project.top;
    Location first{"CMakeLists.txt",5,1}, second{"CMakeLists.txt",8,1};
    assert(project.targets(sc,"add_executable",{"probe","main.cpp"},first));
    assert(project.targets(sc,"target_precompile_headers",{"probe","PRIVATE","first.hpp","<vector>"},first));
    assert(project.targets(sc,"target_precompile_headers",{"probe","PRIVATE","<cstdint>"},second));
    const auto& headers=project.models.at("probe").own.get("PRECOMPILE_HEADERS");
    assert(headers.size()==3 && headers[0].value==u8(root/"first.hpp") && headers[0].at.line==5);
    assert(headers[1].value=="<vector>" && headers[2].value=="<cstdint>" && headers[2].at.line==8);
    assert(project.models.at("probe").exposed.get("PRECOMPILE_HEADERS").empty());
    auto reject=[&](Strings args) {
        try {assert(project.targets(sc,"target_precompile_headers",args,second));}
        catch(const internal::Failure& e) {assert(e.code=="migration-precompile");return;}
        assert(false);
    };
    reject({"probe","PUBLIC","first.hpp"});
    reject({"probe","REUSE_FROM","other"});
    reject({"probe","PRIVATE","\"quoted.hpp\""});
    reject({"probe","PRIVATE","$<CONFIG>"});
    reject({"probe","PRIVATE","<../vector>"});
    assert(headers.size()==3);
    Target model;model.name="probe";model.kind="app";model.output="probe";model.origin=first;
    model.units={{"main.cpp",first,{},false}};
    model.precompile_headers={"first.hpp","<vector>","<cstdint>"};
    assert((model.config().at("native").at("precompile")==Json{{"headers",model.precompile_headers}}));
    model.units.push_back({"other.c",second,{},true});
    try {(void)model.config();assert(false);}
    catch(const internal::Failure& e){assert(e.code=="migration-precompile");}
}
