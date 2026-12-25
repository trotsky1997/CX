// SPDX-License-Identifier: Apache-2.0
#include "cmake_frontend.hpp"
#include <cassert>
#include <chrono>
using namespace cx;
using namespace cx::migration;
using namespace cx::migration::cmake;
int main() {
    const auto root=fs::temp_directory_path()/path("cx-general-test-property-trace-"+std::to_string(std::chrono::steady_clock::now().time_since_epoch().count()));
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
        auto& defining=profile=="Debug"?top:child;
        const auto& origin=profile=="Debug"?at:child_at;
        assert(project.targets(defining,"add_test",{"NAME","feature","COMMAND","probe","value"},origin));
        assert(project.targets(defining,"set_tests_properties",{"feature","PROPERTIES","TIMEOUT","9","LABELS","first;second"},origin));
        if(profile=="Debug")assert(project.targets(defining,"set_property",{"TEST","feature","PROPERTY","DISABLED","OFF"},origin));
        assert(project.packages(defining,"get_property",{"present","TEST","feature","PROPERTY","DISABLED","SET"},origin));
        assert(defining.value("present")==(profile=="Debug"?"1":"0"));
        defining.put("value","stale");
        assert(project.packages(defining,"get_property",{"value","TEST","feature","PROPERTY","DISABLED"},origin));
        assert(profile=="Debug"? defining.value("value")=="OFF":!defining.vars.contains("value"));
        assert(project.targets(top,"target_sources",{"probe","PRIVATE",defining.value("present")=="1"?"debug.cpp":"release.cpp"},selected));
        return project.lower_graph();
    });
    Json receipt,tests=Json::object();
    for(const auto& graph:graphs){
        const auto wanted=graph.profile=="Debug"?"debug.cpp":"release.cpp";
        const auto row=graph.data().at("targets").at(0);
        const auto& native=row.at("config").at("native");
        assert(native.at("sources")==Json::array({"main.cpp",wanted}));
        assert(native.at("timeout")==9 && native.at("tags")==Json::array({"first","second"}));
        const auto& sources=row.at("sources");assert(sources.at(1).at("file")==wanted && sources.at(1).at("origin").at("line")==11);
        record_candidate_origin(receipt,row,graph.profile);
        assert(receipt.at("profiles").at(graph.profile).at("sources")==sources);
        const auto& test=row.at("tests").at(0);
        assert(test.at("name")=="feature" && test.at("arguments")==Json::array({"value"}));
        assert(test.at("labels")==Json::array({"first","second"}) && test.at("timeout")==9);
        record_candidate_test(tests,"probe/feature",test,"probe",graph.profile);
        assert(tests.at("probe/feature").at("origins").at(graph.profile)==test.at("origin"));
        assert(test.at("origin").at("file")==(graph.profile=="Debug"?"CMakeLists.txt":"child/CMakeLists.txt"));
    }
}
