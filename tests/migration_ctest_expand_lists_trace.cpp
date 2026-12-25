// SPDX-License-Identifier: Apache-2.0
#include "cmake_frontend.hpp"
#include <cassert>
#include <chrono>
using namespace cx;
using namespace cx::migration;
using namespace cx::migration::cmake;
int main() {
    const auto root=fs::temp_directory_path()/path("cx-test-argv-trace-"+std::to_string(std::chrono::steady_clock::now().time_since_epoch().count()));
    assert(fs::create_directory(root));struct Cleanup{Path root;~Cleanup(){std::error_code e;fs::remove_all(root,e);}} cleanup{root};
    write(root/"main.cpp","int main(){return 0;}\n");
    Options opts;opts.arg="cmake";Context ctx(root,opts);
    auto graphs=evaluate_profiles(ctx,{"Debug","Release"},[&](const string& profile){
        cx::migration::cmake::Project project(ctx,profile);auto& sc=project.top;
        sc.put("CMAKE_CXX_STANDARD","23");sc.put("CMAKE_CXX_STANDARD_REQUIRED","ON");
        Location at{"CMakeLists.txt",3,1};
        assert(project.targets(sc,"add_executable",{"probe","main.cpp"},at));
        assert(project.targets(sc,"enable_testing",{},at));
        assert(project.targets(sc,"add_test",{"NAME","expanded","COMMAND","probe","$<IF:$<CONFIG:Debug>,a;b,a;b>","space value","a;;b","COMMAND_EXPAND_LISTS"},{"CMakeLists.txt",7,1}));
        assert(project.targets(sc,"add_test",{"NAME","ordinary","COMMAND","probe","a;b","space value"},{"CMakeLists.txt",9,1}));
        return project.lower_graph();
    });
    Json receipt=Json::object();
    for(const auto& graph:graphs){
        const auto row=graph.data().at("targets").at(0);
        const auto& observed=row.at("tests");
        const auto& native=row.at("config").at("native").at("tests");
        assert(native.size()==2 && observed.size()==2);
        assert(native.at(0).at("label")=="expanded");
        assert(native.at(0).at("arguments")==Json::array({"a","b","space value","a","","b"}));
        assert(native.at(1).at("arguments")==Json::array({"a;b","space value"}));
        for(size_t i=0;i<observed.size();++i){
            const auto key="probe/"+observed.at(i).at("name").get<string>();
            record_candidate_test(receipt,key,observed.at(i),"probe",graph.profile);
            assert(receipt.at(key).at("arguments")==native.at(i).at("arguments"));
            assert(receipt.at(key).at("origins").at(graph.profile).at("line")== (i==0?7:9));
        }
    }
}
