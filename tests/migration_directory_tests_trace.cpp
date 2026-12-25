// SPDX-License-Identifier: Apache-2.0
#include "cmake_frontend.hpp"
#include <cassert>
#include <chrono>
using namespace cx;
using namespace cx::migration;
using namespace cx::migration::cmake;
int main() {
    const auto root=fs::temp_directory_path()/path("cx-directory-tests-trace-"+std::to_string(std::chrono::steady_clock::now().time_since_epoch().count()));
    assert(fs::create_directory(root));struct Cleanup{Path root;~Cleanup(){std::error_code e;fs::remove_all(root,e);}} cleanup{root};
    assert(fs::create_directory(root/"child"));
    for(auto file:{"main.cpp","debug.cpp","release.cpp"})write(root/file,"int f(){return 0;}\n");
    Options opt;opt.arg="cmake";Context ctx(root,opt);
    auto graphs=evaluate_profiles(ctx,{"Debug","Release"},[&](const string& profile){
        cx::migration::cmake::Project project(ctx,profile);auto& top=project.top;
        top.put("CMAKE_CXX_STANDARD","23");top.put("CMAKE_CXX_STANDARD_REQUIRED","ON");
        Scope child=top;child.dir=root/"child";child.binary=top.binary/"child";
        Location at{"CMakeLists.txt",4,1},selected{"CMakeLists.txt",11,1},child_at{"child/CMakeLists.txt",3,1};
        assert(project.targets(top,"add_executable",{"probe","main.cpp"},at));
        assert(project.targets(top,"enable_testing",{},at));
        assert(project.targets(top,"add_test",{"NAME","zeta","COMMAND","probe","z"},at));
        auto& defining=profile=="Debug"?top:child;
        assert(project.targets(defining,"add_test",{"NAME","alpha","COMMAND","probe","a"},profile=="Debug"?at:child_at));
        assert(project.variables(top,"get_directory_property",{"names","TESTS"},at));
        assert(project.variables(child,"get_directory_property",{"names","TESTS"},child_at));
        assert(top.value("names")== (profile=="Debug"?"alpha;zeta":"zeta"));
        assert(child.value("names")== (profile=="Debug"?"":"alpha"));
        assert(project.variables(top,"list",{"LENGTH","names","count"},at));
        const auto source=top.value("count")=="2"?"debug.cpp":"release.cpp";
        assert(project.targets(top,"target_sources",{"probe","PRIVATE",source},selected));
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
        assert(row.at("tests").size()==2);
        for(const auto& test:row.at("tests")){
            const auto name=test.at("name").get<string>();
            assert(name=="alpha" || name=="zeta");
            assert(test.at("arguments")==Json::array({name=="alpha"?"a":"z"}));
            record_candidate_test(tests,"probe/"+name,test,"probe",graph.profile);
            assert(tests.at("probe/"+name).at("origins").at(graph.profile)==test.at("origin"));
            assert(test.at("origin").at("file")==(name=="alpha" && graph.profile=="Release"?"child/CMakeLists.txt":"CMakeLists.txt"));
        }
    }
    assert(tests.size()==2);
}
