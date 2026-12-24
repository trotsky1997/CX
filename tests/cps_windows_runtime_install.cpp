// SPDX-License-Identifier: Apache-2.0
#include "cps_windows_install_fixture.hpp"
#include "cps_msvc_modules.hpp"
#include <algorithm>
#include <cassert>
using namespace cx;
using namespace cx::cps;
int main() {
    test::WindowsInstallFixture fixture;
    const auto layouts=fixture.layouts();
    const auto exports=export_native_package_layouts(layouts,fixture.report);
    const auto plans=native_install_runtime_plans(layouts,exports,fixture.report);
    assert(plans && plans->size()==1 && plans->front().plan.files.size()==1);
    assert(plans->front().configuration=="Debug" && plans->front().source_configuration=="dev");
    assert(plans->front().plan.files[0].source==fixture.prefix/"lib/Debug/Front.dll");
    assert(!fs::exists(fixture.prefix));
    auto missing_graph=fixture.report; missing_graph["graph"]["nodes"].erase(1);
    assert(!install_observed_native_packages(fixture.layouts(fixture.root/"missing-graph"),missing_graph));
    assert(!fs::exists(fixture.root/"missing-graph"));
    const auto delivered=install_observed_native_packages(layouts,fixture.report);
    assert(delivered && delivered->at("ok")==true);
    assert(delivered->at("copied").size()==4);
    assert(delivered->at("runtimeStages")[0].at("copiedFiles")==1);
    assert(read(fixture.prefix/"bin/Front.dll")=="owned DLL product fixture");
    assert(read(fixture.prefix/"lib/Debug/Front.lib")=="owned import-library product fixture");
    assert(read(fixture.prefix/"symbols/Front.pdb")=="explicit program-PDB product fixture");
    assert(!fs::exists(fixture.prefix/"bin/Front.lib"));
    const auto installed_manifest=Json::parse(read(fixture.prefix/"lib/cps/App/App.install.json"));
    bool runtime_owned=false;
    for(const auto& file:installed_manifest.at("files"))
        runtime_owned=runtime_owned || (file.at("kind")=="runtime" && file.at("destination")=="bin/Front.dll");
    assert(runtime_owned);
    const auto load=[&](const Path& prefix) {
        auto app=load_package(prefix/"lib/cps/App/App.cps");
        auto front=load_package(prefix/"lib/cps/Front/Front.cps");
        assert(app && front);
        ResolveOptions options; options.preferences={"Debug"};
        options.target={{"kernel","windows"},{"isa","x86_64"}};
        auto resolved=resolve({*app,*front},{"App:App@Debug"},options); assert(resolved);
        assert(resolved->usage.link_libraries==Strings{u8(prefix/"lib/Debug/Front.lib")});
        assert(resolved->usage.runtime_files==Strings{u8(prefix/"lib/Debug/Front.dll")});
        Plan plan; plan.root=prefix; plan.target=machine("windows-x64-msvc");
        Node owner{"consumer","consumer",prefix,false,Json::object(),{"installed"},{}};
        plan.nodes.emplace(owner.id,owner);
        plan.nodes.emplace("installed",Node{"installed","Front",prefix,false,
            {{"installedCps",{{"selected",resolved->selected}}}},{},{}});
        const auto identity=fixture.report.at("artifacts")[1].at("abi");
        cps_msvc_native_identity(plan,owner,identity);
        for(auto& selected:plan.nodes.at("installed").cfg["installedCps"]["selected"])
            if(selected["component"]=="Front") selected["attributes"]["x_cx_native_abi"]["runtime"]="MTd";
        bool wrong_runtime=false;
        try { cps_msvc_native_identity(plan,owner,identity); }
        catch(const internal::Failure&) { wrong_runtime=true; }
        assert(wrong_runtime);
    };
    load(fixture.prefix);
    const auto relocated=fixture.root/"relocated";
    fs::rename(fixture.prefix,relocated);
    load(relocated);
    auto failed_abi=fixture.report;
    failed_abi["artifacts"][1]["importLibrary"]["abi"]["runtime"]="MTd";
    bool mismatch=false; try { export_native_package_layouts(layouts,failed_abi); }
    catch(const std::invalid_argument&) { mismatch=true; }
    assert(mismatch);
    auto no_companion=fixture.report;
    no_companion["artifacts"][1].erase("importLibrary");
    bool absent=false; try { export_native_package_layouts(layouts,no_companion); }
    catch(const std::invalid_argument&) { absent=true; }
    assert(absent);
    auto collision=fixture.layouts(fixture.root/"collision");
    collision[0].configurations[0].artifacts[0].destination="bin/Front.dll";
    assert(!install_observed_native_packages(collision,fixture.report,true));
    assert(!fs::exists(fixture.root/"collision"));
    auto provided=fixture.layouts(fixture.root/"provided");
    provided[1].configurations[0].artifacts[0].destination="bin/Front.dll";
    const auto colocated=install_observed_native_packages(provided,fixture.report);
    assert(colocated && colocated->at("ok")==true);
    assert(colocated->at("runtimeStages")[0].at("copiedFiles")==0);
    assert(colocated->at("runtimeStages")[0].at("providedByInstallation").size()==1);
    const auto references=Json::parse(read(fixture.root/"provided/lib/cps/App/App.install.json"));
    assert(references.at("runtimeReferences").size()==1 && references.at("files").size()==1);
    auto wrong_relation=layouts;
    wrong_relation[0].description["components"]["App"].erase("requires");
    assert(!install_observed_native_packages(wrong_relation,fixture.report));
}
