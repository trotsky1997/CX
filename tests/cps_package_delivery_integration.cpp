// SPDX-License-Identifier: Apache-2.0
#include "cps_native_install_runtime.hpp"
#include "cps_multi_configuration_artifacts.hpp"
#include "cps_installed_component_query.hpp"
#include "cps_filesets.hpp"
#include <cassert>
using namespace cx;
using namespace cx::cps;
int main() {
    Temp arena; const auto root=fs::absolute(arena.dir).lexically_normal();
    fs::create_directories(root/"source/include");
    write(root/"source/include/geometry.hpp","#pragma once\nstruct Point { float x,y; };\n");
    Json mapping{{"format","cx-cps-native-package-layout/1"},{"packages",Json::array({
        {{"package","Geometry"},{"version","1.0"},{"descriptor","lib/cps/Geometry/Geometry.cps"},
         {"sourceRoot",u8(root/"source")},
         {"description",{{"cps_version","0.15"},{"name","Geometry"},{"version","1.0"},
             {"default_components",Strings{"Headers"}},{"components",{{"Headers",{{"type","interface"}}}}}}},
         {"publicHeaders",Json::array({{{"component","Headers"},{"sourceRoot",u8(root/"source/include")},
             {"installInclude","include/Geometry"},{"headers",Strings{"geometry.hpp"}}}})}}
    })}};
    auto layouts=native_package_layout_input(mapping,root/"installed"); assert(layouts);
    auto exports=export_native_report_batch(*layouts,Json::object()); assert(exports.size()==1);
    assert(exports[0].install_manifest.at("artifactObservation").at("buildRequired")==false);
    auto installed=install_observed_native_packages(*layouts,Json::object()); assert(installed && installed->at("ok")==true);
    assert(read(root/"installed/include/Geometry/geometry.hpp").find("struct Point")!=string::npos);
    auto package=load_package(root/"installed/lib/cps/Geometry/Geometry.cps"); assert(package);
    auto selected=select_component(*package,"Headers",{}); assert(selected);
    auto usage=component_usage(*package,*selected,"cpp",false); assert(usage);
    assert(std::find(usage->includes.begin(),usage->includes.end(),u8(root/"installed/include/Geometry"))!=usage->includes.end());
    auto info=installed_component_query(root/"installed","lib/cps/Geometry/Geometry.install.json",{"Geometry","","Headers"});
    assert(info && info->at("files").size()==1);
    // Binary binding without a completed report never becomes an interface success.
    auto bad=*layouts; bad[0].configurations={{"dev","Debug",{{"missing","lib/Missing.a"}}}};
    assert(!install_observed_native_packages(bad,Json::object()));

    fs::create_directories(root/"build");
    write(root/"build/geometry.ifc","explicit observed IFC mapping fixture");
    const Json abi{{"family","msvc"},{"target","x64"},{"configuration","dev"},{"runtime","MDd"},
        {"toolsetVersion","14.40"},{"sdkVersion","10.0"},{"standard",20}};
    const Json identity{{"compiler","msvc"},{"compiler_version","14.40"},{"target","windows-x64-msvc"},
        {"abi","msvc"},{"cpp_standard","20"},{"stdlib","msvc"},{"bmi_format","ifc"},{"toolset","14.40"},{"crt","MDd"}};
    auto module_mapping=mapping;
    auto& entry=module_mapping["packages"][0];
    entry["target"]="windows-x64-msvc";
    entry["configurations"]=Json::array({{{"sourceConfiguration","dev"},{"configuration","Debug"},{"artifacts",Json::array()}}});
    entry["modules"]=Json::array({{{"component","Headers"},{"node","geometry"},{"name","geometry"},
        {"configuration","Debug"},{"sourceConfiguration","dev"},{"destination","lib/ifc/Debug/geometry.ifc"},
        {"metadataDestination","lib/cps/Geometry/Geometry.Debug.modules.json"},{"identity",identity}}});
    Json report{{"format","cx-build-artifacts/1"},{"command","build"},{"ok",true},{"status","produced"},
        {"target","windows-x64-msvc"},{"configuration","dev"},{"artifacts",Json::array()},
        {"modules",Json::array({{{"node","geometry"},{"module_name","geometry"},{"kind","prebuilt_bmi"},{"role","prebuilt_bmi"},
            {"configuration","dev"},{"target","windows-x64-msvc"},{"package","Geometry"},{"version","1.0"},{"path",u8(root/"build/geometry.ifc")},
            {"identity",identity},{"abi",abi},{"imports",Json::array()},{"present",true}}})}};
    auto module_layouts=native_package_layout_input(module_mapping,root/"with-modules"); assert(module_layouts);
    auto module_install=install_observed_native_packages(*module_layouts,report); assert(module_install && module_install->at("ok")==true);
    assert(fs::is_regular_file(root/"with-modules/lib/ifc/Debug/geometry.ifc"));
    const auto metadata=Json::parse(read(root/"with-modules/lib/cps/Geometry/Geometry.Debug.modules.json"));
    assert(metadata.at("format")=="cx-cps-msvc-modules/1");
    assert(metadata.at("modules")[0].at("abi")==abi);
    auto exported=load_package(root/"with-modules/lib/cps/Geometry/Geometry.cps"); assert(exported);
    auto component=select_component(*exported,"Headers",{"Debug"},"Debug"); assert(component);
    auto files=expand_file_sets(*exported,component->attributes); assert(files && files->size()==2);
    auto request=modules::request(*exported,*component,{"windows-x64-msvc","msvc","14.40","MDd","Debug"});
    assert(request && *request);
    auto queried=installed_component_query(root/"with-modules","lib/cps/Geometry/Geometry.install.json",{"Geometry","Debug","Headers"});
    assert(queried && queried->at("files").size()>=3);
    auto wrong=report; wrong["modules"][0]["abi"]["runtime"]="MD";
    auto rejected=install_observed_native_packages(*module_layouts,wrong);
    assert(!rejected);
}
