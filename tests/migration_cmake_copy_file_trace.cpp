// SPDX-License-Identifier: Apache-2.0
#include "cmake_frontend.hpp"
#include <cassert>
#include <chrono>
using namespace cx;
using namespace cx::migration;
using namespace cx::migration::cmake;
int main() {
    const auto root=fs::temp_directory_path()/path("cx-migration-copy-trace-"+std::to_string(std::chrono::steady_clock::now().time_since_epoch().count()));
    assert(fs::create_directory(root));struct Cleanup{Path root;~Cleanup(){std::error_code e;fs::remove_all(root,e);}} cleanup{root};
    const string debug="int generated_value(){return 10;}\r\n", release="int generated_value(){return 20;}\r\n";
    write(root/"debug.cpp.in",debug);write(root/"release.cpp.in",release);
    write(root/"main.cpp","int generated_value(); int main(){return generated_value()==0;}\n");
    Options opt;opt.arg="cmake";Context ctx(root,opt);Location at{"CMakeLists.txt",8,1};
    auto graphs=evaluate_profiles(ctx,{"Debug","Release"},[&](const string& profile){
        cx::migration::cmake::Project project(ctx,profile);auto& sc=project.top;
        sc.put("CMAKE_CXX_STANDARD","23");sc.put("CMAKE_CXX_STANDARD_REQUIRED","ON");
        const auto file=u8(sc.binary/"generated.cpp");
        assert(project.files(sc,"file",{"COPY_FILE",profile=="Debug"?"debug.cpp.in":"release.cpp.in",file,"RESULT","copy_status"},at));
        assert(sc.value("copy_status")=="0" && ctx.available(path(file),at));
        assert(project.targets(sc,"add_executable",{"probe","main.cpp",file},at));
        return project.lower_graph();
    });
    assert(ctx.generated.size()==2);
    assert(ctx.generated.at("cx-generated/Debug/generated.cpp")==debug);
    assert(ctx.generated.at("cx-generated/Release/generated.cpp")==release);
    assert(ctx.sources.contains("debug.cpp.in") && ctx.sources.contains("release.cpp.in"));
    Json receipt;
    for(const auto& graph:graphs) {
        const auto file="cx-generated/"+graph.profile+"/generated.cpp";
        const auto row=graph.data().at("targets").at(0);
        assert(row.at("config").at("native").at("sources")==Json::array({"main.cpp",file}));
        assert(row.at("sources").at(1).at("file")==file);
        record_candidate_origin(receipt,row,graph.profile);
        assert(receipt.at("profiles").at(graph.profile).at("sources")==row.at("sources"));
    }
    assert(!fs::exists(root/"cx-generated") && read(root/"debug.cpp.in")==debug && read(root/"release.cpp.in")==release);
}
