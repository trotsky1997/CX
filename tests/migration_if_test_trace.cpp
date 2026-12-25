// SPDX-License-Identifier: Apache-2.0
#include "cmake_frontend.hpp"
#include <cassert>
#include <chrono>
using namespace cx;
using namespace cx::migration;
using namespace cx::migration::cmake;
int main() {
    const auto root=fs::temp_directory_path()/path("cx-if-test-trace-"+std::to_string(std::chrono::steady_clock::now().time_since_epoch().count()));
    assert(fs::create_directory(root));struct Cleanup{Path root;~Cleanup(){std::error_code e;fs::remove_all(root,e);}} cleanup{root};
    assert(fs::create_directory(root/"child"));
    for(auto file:{"main.cpp","debug.cpp","release.cpp"})write(root/file,"int f(){return 0;}\n");
    Options opt;opt.arg="cmake";Context ctx(root,opt);
    auto graphs=evaluate_profiles(ctx,{"Debug","Release"},[&](const string& profile){
        cx::migration::cmake::Project project(ctx,profile);auto& top=project.top;
        top.put("CMAKE_CXX_STANDARD","23");top.put("CMAKE_CXX_STANDARD_REQUIRED","ON");
        Scope child=top;child.dir=root/"child";child.binary=top.binary/"child";
        Location at{"CMakeLists.txt",4,1},selected{"CMakeLists.txt",11,1};
        assert(project.targets(top,"add_executable",{"probe","main.cpp"},at));
        assert(project.targets(top,"enable_testing",{},at));
        auto& defining=profile=="Debug"?top:child;
        const Location test_origin=profile=="Debug"?Location{"CMakeLists.txt",7,1}:Location{"child/CMakeLists.txt",3,1};
        assert(project.targets(defining,"add_test",{"NAME","feature","COMMAND","probe","value"},test_origin));
        Command predicate{"if",at,{{"TEST",Form::raw,at},{"feature",Form::raw,at}}};
        const bool local=project.condition(top,predicate);
        assert(local==(profile=="Debug") && project.condition(child,predicate)==!local);
        assert(project.targets(top,"target_sources",{"probe","PRIVATE",local?"debug.cpp":"release.cpp"},selected));
        return project.lower_graph();
    });
    Json receipt,tests=Json::object();
    for(const auto& graph:graphs){
        const auto wanted=graph.profile=="Debug"?"debug.cpp":"release.cpp";
        const auto row=graph.data().at("targets").at(0);
        assert(row.at("config").at("native").at("sources")==Json::array({"main.cpp",wanted}));
        const auto& sources=row.at("sources");assert(sources.at(1).at("file")==wanted && sources.at(1).at("origin").at("line")==11);
        record_candidate_origin(receipt,row,graph.profile);
        assert(receipt.at("profiles").at(graph.profile).at("sources")==sources);
        const auto& test=row.at("tests").at(0);
        assert(test.at("name")=="feature" && test.at("arguments")==Json::array({"value"}));
        record_candidate_test(tests,"probe/feature",test,"probe",graph.profile);
        assert(tests.at("probe/feature").at("origins").at(graph.profile)==test.at("origin"));
        assert(test.at("origin").at("file")== (graph.profile=="Debug"?"CMakeLists.txt":"child/CMakeLists.txt"));
    }
}
