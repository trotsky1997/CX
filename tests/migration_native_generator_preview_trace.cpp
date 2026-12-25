// SPDX-License-Identifier: Apache-2.0
#include "cmake_frontend.hpp"
#include "native_generator_preview.hpp"
#include <cassert>
#include <chrono>
using namespace cx;
using namespace cx::migration;
using namespace cx::migration::cmake;
int main() {
    const auto root=fs::temp_directory_path()/path("cx-generator-directory-preview-"+std::to_string(std::chrono::steady_clock::now().time_since_epoch().count()));
    assert(fs::create_directory(root));struct Cleanup{Path root;~Cleanup(){std::error_code e;fs::remove_all(root,e);}} cleanup{root};
    const auto source=root/"original", stage=root/"candidate";
    assert(fs::create_directory(source));assert(fs::create_directory(stage));
    assert(fs::create_directory(source/"source-empty"));assert(fs::create_directory(source/"present"));
    assert(fs::create_directory(stage/"present"));
    write(source/"main.cpp","int main(){return 0;}\n");
    const string body="raise RuntimeError(\"static migration must not execute the generator\")\n";
    write(source/"generator.py",body);
    write(source/"config.hpp.in","#define CONFIG_VALUE 4\n");
    write(stage/"main.cpp","int main(){return 0;}\n");write(stage/"generator.py",body);
    Options opt;opt.arg="cmake";Context ctx(source,opt);cx::migration::cmake::Project project(ctx,"Debug");
    auto& top=project.top;top.put("CMAKE_CXX_STANDARD","23");top.put("CMAKE_CXX_STANDARD_REQUIRED","ON");
    Location at{"CMakeLists.txt",8,1};
    const auto output=u8(top.binary/"future/generated.cpp");
    assert(project.custom_command(top,"add_custom_command",{"OUTPUT",output,"COMMAND","python3",u8(source/"generator.py"),output,"DEPENDS","generator.py","VERBATIM"},at));
    assert(project.targets(top,"add_executable",{"probe","main.cpp",output},at));
    auto graph=project.lower_graph();
    const auto row=graph.data().at("targets").at(0);
    const auto& config=row.at("config").at("native");
    const string generated="cx-generated/Debug/future/generated.cpp";
    assert(config.at("sources")==Json::array({"main.cpp",generated}));
    const auto* selected=native_generators(config,false);assert(selected);
    const auto outputs=native_generated_outputs(config,false);
    assert(outputs==Strings{generated});
    Json probes=Json::object();
    const auto trace=materialize_candidate_directories(source,stage,{"present","source-empty","cx-generated/Debug/future"},
        std::set<string>(outputs.begin(),outputs.end()),probes);
    assert(trace.size()==3 && fs::is_directory(stage/"cx-generated/Debug/future"));
    assert(probes.at("source-empty").at("directory")==true);
    assert(!fs::exists(stage/path(generated)));
    // Lower emits represented action graph; projection consumes these exact
    // generated action rows. The complete plan call validates with generator_plan
    // before invoking the same projection.
    auto projection=project_native_generator_preview(stage,"probe",*selected);
    for(const auto& f:native_sources(config,false))projection.observe(stage,"probe",f.get<string>(),"source");
    assert(projection.blockers.empty() && projection.tasks.size()==1 && projection.permissions.size()==1);
    assert(projection.tasks[0].at("outputs")==Json::array({generated}));
    assert(projection.inputs.back().at("generatedBy")==projection.tasks[0].at("id"));
    assert(projection.inputs.back().at("present")==false && projection.inputs.back().at("pendingGeneration")==true);
    assert(!fs::exists(stage/path(generated)) && read(stage/"generator.py")==body);
}
