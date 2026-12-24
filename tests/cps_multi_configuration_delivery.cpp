// SPDX-License-Identifier: Apache-2.0
#include "cps_windows_install_fixture.hpp"
#include "cps_multi_configuration_artifacts.hpp"
#include "cps_installed_component_query.hpp"
#include <cassert>
using namespace cx;
using namespace cx::cps;
int main() {
    test::WindowsInstallFixture fixture;
    auto release=fixture.report;
    release["configuration"]="release";
    fs::create_directories(fixture.root/"build/release");
    for(auto& artifact:release["artifacts"]) {
        artifact["configuration"]="release"; artifact["abi"]["configuration"]="release"; artifact["abi"]["runtime"]="MD";
        const auto primary=fixture.root/"build/release"/path(artifact.at("path").get<string>()).filename();
        write(primary,"distinct release product fixture"); artifact["path"]=u8(primary);
        if(artifact.contains("importLibrary")) {
            const auto file=fixture.root/"build/release"/path(artifact["importLibrary"]["path"].get<string>()).filename();
            write(file,"distinct release link product fixture");
            artifact["importLibrary"]["path"]=u8(file); artifact["importLibrary"]["abi"]=artifact.at("abi");
        }
        for(auto& debug:artifact["debugArtifacts"]) {
            const auto file=fixture.root/"build/release"/path(debug["path"].get<string>()).filename();
            write(file,"distinct release debug product fixture"); debug["path"]=u8(file);
        }
    }
    auto mapping=fixture.mapping;
    for(auto& package:mapping["packages"]) {
        package["target"]="windows-x64-msvc";
        auto& debug=package["configurations"][0];
        if(package.at("package")=="App") {
            debug["artifacts"][0]["destination"]="bin/Debug/App.exe";
            package["runtimeStages"][0]["destination"]="bin/Debug";
            package["runtimeStages"].push_back({{"node","app"},{"configuration","Release"},{"destination","bin/Release"}});
        } else debug["artifacts"][0]["debugDestinations"]["program-pdb"]="symbols/Debug/Front.pdb";
        auto optimized=debug;
        optimized["sourceConfiguration"]="release"; optimized["configuration"]="Release";
        for(auto& binding:optimized["artifacts"]) {
            auto destination=binding["destination"].get<string>();
            auto position=destination.find("Debug"); if(position!=string::npos) destination.replace(position,5,"Release");
            binding["destination"]=destination;
            if(binding.contains("linkDestination")) binding["linkDestination"]="lib/Release/Front.lib";
            if(binding.contains("debugDestinations")) binding["debugDestinations"]["program-pdb"]="symbols/Release/Front.pdb";
        }
        package["configurations"].push_back(std::move(optimized));
    }
    auto layouts=native_package_layout_input(mapping,fixture.prefix); assert(layouts);
    Json bundle{{"format","cx-build-artifact-reports/1"},{"reports",Json::array({
        Json{{"artifactReport",fixture.report}},Json{{"artifactReport",release}}})}};
    auto exports=export_native_report_batch(*layouts,bundle);
    assert(exports.size()==2);
    for(const auto& package:exports) {
        assert(package.install_manifest.at("files").is_array());
        assert(package.install_manifest.at("configurationManifests").size()==2);
        auto selected=installed_component_query(package.install_manifest,{package.package,"Release",""});
        assert(selected);
        assert(!installed_component_query(package.install_manifest,{package.package,"Absent",""}));
        for(const auto& file:selected->at("files"))
            assert(!file.contains("configuration") || file.at("configuration")=="Release");
    }
    auto stages=native_install_runtime_plans(*layouts,exports,bundle); assert(stages && stages->size()==2);
    auto installed=install_observed_native_packages(*layouts,bundle); assert(installed && installed->at("ok")==true);
    assert(read(fixture.prefix/"bin/Debug/Front.dll")=="owned DLL product fixture");
    assert(read(fixture.prefix/"bin/Release/Front.dll")=="distinct release product fixture");
    auto incomplete=bundle; incomplete["reports"].erase(incomplete["reports"].begin()+1);
    auto missing=install_observed_native_packages(*layouts,incomplete);
    assert(!missing);
}
