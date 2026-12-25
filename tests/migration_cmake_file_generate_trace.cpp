// SPDX-License-Identifier: Apache-2.0
#include "cmake_frontend.hpp"
#include <cassert>
#include <chrono>
using namespace cx;
using namespace cx::migration;
using namespace cx::migration::cmake;
int main() {
    const auto root=fs::temp_directory_path()/path("cx-migration-file-generate-trace-"+std::to_string(std::chrono::steady_clock::now().time_since_epoch().count()));
    assert(fs::create_directory(root));struct Cleanup{Path root;~Cleanup(){std::error_code e;fs::remove_all(root,e);}} cleanup{root};
    const string source="int generated_value(){return $<IF:$<CONFIG:Debug>,10,20>;}";
    write(root/"value.cpp.in",source);write(root/"main.cpp","int generated_value();int main(){return generated_value()==0;}\n");
    Options opt;opt.arg="cmake";Context ctx(root,opt);Location at{"CMakeLists.txt",8,1};
    auto graphs=evaluate_profiles(ctx,{"Debug","Release"},[&](const string& profile){
        cx::migration::cmake::Project project(ctx,profile);auto& sc=project.top;
        sc.put("CMAKE_CXX_STANDARD","23");sc.put("CMAKE_CXX_STANDARD_REQUIRED","ON");
        assert(project.files(sc,"file",{"GENERATE","OUTPUT","value-$<CONFIG>.cpp","INPUT","value.cpp.in",
            "CONDITION","$<TARGET_EXISTS:probe>","NEWLINE_STYLE","LF"},at));
        const auto file=u8(sc.binary/path("value-"+profile+".cpp"));
        assert(!ctx.available(path(file),at));
        assert(project.targets(sc,"add_executable",{"probe","main.cpp",file},at));
        assert(project.files(sc,"file",{"GENERATE","OUTPUT","debug-only.txt","CONTENT","Debug","CONDITION","$<CONFIG:Debug>"},at));
        return project.lower_graph();
    });
    assert(ctx.generated.size()==3);
    assert(ctx.generated.at("cx-generated/Debug/value-Debug.cpp")=="int generated_value(){return 10;}\n");
    assert(ctx.generated.at("cx-generated/Release/value-Release.cpp")=="int generated_value(){return 20;}\n");
    assert(ctx.generated.at("cx-generated/Debug/debug-only.txt")=="Debug");
    assert(!ctx.generated.contains("cx-generated/Release/debug-only.txt") && ctx.sources.contains("value.cpp.in"));
    Json receipt;
    for(const auto& graph:graphs) {
        const auto file="cx-generated/"+graph.profile+"/value-"+graph.profile+".cpp";
        const auto row=graph.data().at("targets").at(0);
        assert(row.at("config").at("native").at("sources")==Json::array({"main.cpp",file}));
        assert(row.at("sources").at(1).at("file")==file);
        record_candidate_origin(receipt,row,graph.profile);
        assert(receipt.at("profiles").at(graph.profile).at("sources")==row.at("sources"));
    }
    assert(!fs::exists(root/"cx-generated") && read(root/"value.cpp.in")==source);
}
