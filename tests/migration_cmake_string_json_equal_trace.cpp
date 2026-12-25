// SPDX-License-Identifier: Apache-2.0
#include "cmake_frontend.hpp"
#include <cassert>
#include <chrono>
using namespace cx;
using namespace cx::migration;
using namespace cx::migration::cmake;
int main() {
    const auto root=fs::temp_directory_path()/path("cx-migration-json-equal-trace-"+std::to_string(std::chrono::steady_clock::now().time_since_epoch().count()));
    assert(fs::create_directory(root));struct Cleanup{Path root;~Cleanup(){std::error_code e;fs::remove_all(root,e);}} cleanup{root};
    for(const auto& name: {"src/main.cpp","shared.cpp","src/debug.cpp","src/release.cpp"}) {
        auto file=root/path(name);fs::create_directories(file.parent_path());write(file,"// local source\n");
    }
    Options opt;opt.arg="cmake";Context ctx(root,opt);Location at{"CMakeLists.txt",12,2};
    const string metadata=R"({"Debug":["src/main.cpp","shared.cpp","src/debug.cpp"],"Release":["src/main.cpp","shared.cpp","src/release.cpp"]})";
    auto graphs=evaluate_profiles(ctx,{"Debug","Release"},[&](const string& profile){
        Scope sc;sc.dir=root;sc.binary=root/path("cx-generated/"+profile);
        const string current=profile=="Debug"?R"({"flag":true,"mode":[1,null]})":R"({"flag":true,"mode":[2,null]})";
        string_json_read(sc,{"JSON","decoy","EQUAL",current,profile=="Debug"?R"({"mode":[1.0,null],"flag":true})":R"({"mode":[2,null],"flag":"ON"})"},at,ctx);
        assert(sc.value("decoy")=="OFF");
        string_json_read(sc,{"JSON","match","EQUAL",current,R"({"mode":[1,null],"flag":true})"},at,ctx);
        const string selected=sc.value("match")=="ON"?"Debug":"Release";
        assert(selected==profile);
        string_json_read(sc,{"JSON","array","GET",metadata,selected},at,ctx);
        Target target;target.name="probe";target.kind="app";target.output="probe";target.origin=at;
        for(int i=0;i<3;++i) {
            string_json_read(sc,{"JSON","source","GET",sc.value("array"),std::to_string(i)},at,ctx);
            target.units.push_back({ctx.file(root,sc.value("source"),at),at,{},false});
        }
        Graph g;g.profile=profile;g.targets.emplace("probe",target);g.roots={"probe"};return g;
    });
    Json receipt;
    for(const auto& graph:graphs) {
        const auto row=graph.data().at("targets").at(0);
        const auto expected=Json::array({"src/main.cpp","shared.cpp",graph.profile=="Debug"?"src/debug.cpp":"src/release.cpp"});
        assert(row.at("config").at("native").at("sources")==expected);
        record_candidate_origin(receipt,row,graph.profile);
        const auto& records=receipt.at("profiles").at(graph.profile).at("sources");
        assert(records.size()==3);
        for(size_t i=0;i<records.size();++i) assert(records.at(i).at("file")==expected.at(i));
    }
    assert(ctx.generated.empty() && !fs::exists(root/"cx-generated"));
}
