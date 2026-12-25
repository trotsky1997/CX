// SPDX-License-Identifier: Apache-2.0
#include "cmake_frontend.hpp"
#include <cassert>
#include <chrono>
using namespace cx;
using namespace cx::migration;
using namespace cx::migration::cmake;
int main() {
    const auto root=fs::temp_directory_path()/path("cx-migration-file-size-trace-"+std::to_string(std::chrono::steady_clock::now().time_since_epoch().count()));
    assert(fs::create_directory(root));struct Cleanup{Path root;~Cleanup(){std::error_code e;fs::remove_all(root,e);}} cleanup{root};
    const string input{"a\r\n\0b",5};write(root/"meta.bin",input);
    for(auto file:{"main.cpp","small.cpp","large.cpp"})write(root/file,"int f(){return 0;}\n");
    Options opt;opt.arg="cmake";Context ctx(root,opt);
    auto graphs=evaluate_profiles(ctx,{"Debug","Release"},[&](const string& profile){
        cx::migration::cmake::Project project(ctx,profile);auto& sc=project.top;
        sc.put("CMAKE_CXX_STANDARD","23");sc.put("CMAKE_CXX_STANDARD_REQUIRED","ON");
        Location at{"CMakeLists.txt",4,1},selected{"CMakeLists.txt",11,1};
        assert(project.files(sc,"file",{"SIZE","meta.bin","length"},at));
        assert(sc.value("length")=="5");
        const auto virtual_file=u8(sc.binary/"material.bin");
        const string value=profile=="Debug"?"abc":"abcd";
        assert(project.files(sc,"file",{"WRITE",virtual_file,value},at));
        assert(project.files(sc,"file",{"SIZE",virtual_file,"generatedLength"},at));
        auto chosen=sc.value("generatedLength")=="3"?"small.cpp":"large.cpp";
        assert(project.targets(sc,"add_executable",{"probe","main.cpp",chosen},selected));
        return project.lower_graph();
    });
    assert(ctx.sources.contains("meta.bin"));
    assert(ctx.generated.at("cx-generated/Debug/material.bin")=="abc");
    assert(ctx.generated.at("cx-generated/Release/material.bin")=="abcd");
    Json receipt;
    for(const auto& graph:graphs){
        const auto wanted=graph.profile=="Debug"?"small.cpp":"large.cpp";
        const auto row=graph.data().at("targets").at(0);
        assert(row.at("config").at("native").at("sources")==Json::array({"main.cpp",wanted}));
        const auto& sources=row.at("sources");
        assert(sources.at(1).at("file")==wanted && sources.at(1).at("origin").at("line")==11);
        record_candidate_origin(receipt,row,graph.profile);
        assert(receipt.at("profiles").at(graph.profile).at("sources")==sources);
    }
    assert(read(root/"meta.bin")==input && !fs::exists(root/"cx-generated"));
}
