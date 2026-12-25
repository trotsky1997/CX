// SPDX-License-Identifier: Apache-2.0
#include "manifest.hpp"
#include "migration_ir.hpp"
#include <cassert>
#include <chrono>
using namespace cx;
using namespace cx::migration;
int main() {
    const auto root=fs::temp_directory_path()/path("cx-generator-manifest-projection-"+std::to_string(std::chrono::steady_clock::now().time_since_epoch().count()));
    assert(fs::create_directory(root));struct Cleanup{Path root;~Cleanup(){std::error_code e;fs::remove_all(root,e);}} cleanup{root};
    const auto source=root/"source", candidate=root/"candidate";
    fs::create_directories(source/"source-empty");fs::create_directories(source/"present");
    fs::create_directories(candidate/"present");fs::create_directories(candidate/"cx-generated/Debug/configured");
    const string body="#define CONFIG_VALUE 4\n";
    write(source/"generator.py","raise RuntimeError('must not execute')\n");
    write(candidate/"generator.py",read(source/"generator.py"));
    write(source/"present/header.hpp","#pragma once\n");write(candidate/"present/header.hpp",read(source/"present/header.hpp"));
    write(candidate/"cx-generated/Debug/configured/config.hpp",body);
    Location loc{"CMakeLists.txt",6,1};
    GeneratorAction action;action.id="future";action.program="python3";
    action.arguments={"../../generator.py","../../cx-generated/Debug/future/generated.cpp"};
    action.directory="cx-generated/Debug";action.inputs={"generator.py"};
    action.outputs={"cx-generated/Debug/future/generated.cpp"};
    action.origin=loc;action.provenance={{"frontend","cmake"},{"configuration","Debug"},{"customTarget",""},{"verbatim",true}};
    Target target;target.name="probe";target.kind="app";target.output="probe";target.origin={"CMakeLists.txt",12,1};
    target.units={{"main.cpp",target.origin,{},false},{action.outputs[0],target.origin,{},false}};
    target.common.includes={"present","source-empty","cx-generated/Debug/configured","cx-generated/Debug/future"};
    target.auxiliary={"generator.py"};target.generators={action};
    Graph graph;graph.profile="Debug";graph.targets.emplace("probe",target);graph.roots={"probe"};graph.generators={action};
    const auto row=graph.data().at("targets").at(0);
    auto config=row.at("config");config["name"]="probe";config["version"]="0.1.0";
    const auto emitted=manifest_document(config);
    write(candidate/"cx.toml",emit_toml(emitted));
    const auto roundtrip=check_manifest(parse_toml(read(candidate/"cx.toml"),"cx.toml"),"cx.toml",false);
    const auto native=roundtrip.at("native");
    const auto& wrapper=native.at("generators");assert(wrapper.at("schema")=="cx-generated-plan/1");
    assert(wrapper.at("actions").at(0).at("provenance")==action.provenance);
    assert(wrapper.at("actions").at(0).at("origin")==action.origin.data());
    assert(native.at("sources")==Json::array({"main.cpp",action.outputs[0]}));
    std::set<string> inputs,dirs;const std::set<string> outputs={action.outputs[0]};
    collect_candidate_action_material(source,native,outputs,Json::object(),inputs,dirs);
    assert(inputs==std::set<string>({"generator.py"}));
    const auto includes=native.at("common").at("includes").get<Strings>();
    dirs.insert(includes.begin(),includes.end());
    Json probes=Json::object();
    const auto trace=materialize_candidate_directories(source,candidate,dirs,outputs,probes);
    assert(trace==Json::array({Json{{"path","cx-generated/Debug/configured"},{"outcome","present"}},
      Json{{"path","cx-generated/Debug/future"},{"outcome","created-generated"}},
      Json{{"path","present"},{"outcome","present"}},Json{{"path","source-empty"},{"outcome","created-source"}}}));
    assert(probes.at("source-empty").at("directory")==true);
    assert(read(candidate/"cx-generated/Debug/configured/config.hpp")==body);
    assert(read(candidate/"present/header.hpp")==read(source/"present/header.hpp"));
    assert(read(candidate/"generator.py")==read(source/"generator.py"));
    assert(!fs::exists(candidate/path(action.outputs[0])) && !fs::exists(source/"cx-generated"));
}
