// SPDX-License-Identifier: Apache-2.0
// Source-only normal exporter -> CPS parse/resolve/native argv units.
// Argument explicitly identifies the CX workspace whose four manifests are used.
#include "../src/cps_workspace_export.hpp"
#include "../src/manifest.hpp"
#include <algorithm>
#include <fstream>
#include <iostream>
#include <iterator>
#include <stdexcept>
using namespace cx;
namespace {
void require(bool value,const char* reason) { if(!value) throw std::runtime_error(reason); }
template<class T> T take(cps::Result<T> value) {
    if(!value) throw std::runtime_error(value.error().message); return std::move(*value);
}
Json mapping() {
    Json result={{"format","cx-cps-workspace-installation/1"},{"configuration","Release"},
        {"platform",{{"kernel","linux"},{"isa","x86_64"}}},{"packages",Json::object()}};
    for(const auto* name:{"cx-core","cx-model","cx-tensor","cx-gpui"}) {
        result["packages"][name]={{"manifest",string("packages/")+name+"/cx.toml"},
            {"installedPath",string("lib/lib")+name+".a"},{"includePaths",{{"support","include"}}},
            {"usage",{{"compile_features",Json::array({"cxx_std_23"})}}}};
    }
    result["packages"]["cx-model"]["includePaths"]["examples/core-next/compat"]="include/cx-model-compat";
    for(const auto* name:{"cx-tensor","cx-gpui"}) result["packages"][name]["dependencyMappings"]=
        {{"cx-core",{{"visibility","PUBLIC"},{"reference","cx-core:cx-core@@"}}}};
    result["packages"]["cx-gpui"]["nativeTarget"]="linux-x64";
    return result;
}
Json manifests(const Path& root,const Json& selected) {
    Json result=Json::object();
    for(const auto& [name,entry]:selected["packages"].items()) {
        const auto file=root/path(entry["manifest"].get<string>());
        std::ifstream input(file,std::ios::binary);
        require(input.good(),"explicit self package fixture manifest must be readable");
        result[name]=parse_toml(string(std::istreambuf_iterator<char>(input),{}),u8(file));
    }
    return result;
}
std::vector<cps::Package> packages(const Json& batch,const Path& prefix) {
    std::vector<cps::Package> result;
    for(const auto& [relative,document]:batch["files"].items())
        result.push_back(take(cps::parse_package(document,prefix/path(relative))));
    return result;
}
bool contains(const Json& values,const string& value) { return std::find(values.begin(),values.end(),Json(value))!=values.end(); }
void actual_self_closure(const Path& root,const Json& raw) {
    const auto selected=mapping();
    const auto batch=take(cps::export_workspace_installation(root,selected));
    require(batch["files"].size()==4 && batch["packages"].size()==4,"all four explicit real manifests produce concrete CPS documents");
    const auto& tensor=batch["files"]["lib/cps/cx-tensor/cx-tensor.cps"];
    require(tensor["name"]==raw["cx-tensor"]["package"]["name"] && tensor["version"]==raw["cx-tensor"]["package"]["version"] &&
        tensor["requires"]["cx-core"]["components"]==Json::array({"cx-core"}),"actual package identities and package-level dependency names must survive export");
    require(tensor["cps_path"]=="@prefix@/lib/cps/cx-tensor" &&
        tensor["components"]["cx-tensor"]["configurations"]["Release"]["requires"]==Json::array({"cx-core:cx-core@@"}),
        "descriptor parent and same-configuration reference must be truly consumable");
    const auto prefix=fs::absolute(root/"work/cps-self-source-fixture-prefix").lexically_normal();
    auto loaded=packages(batch,prefix);
    cps::ResolveOptions options; options.preferences={"Release"}; options.target=selected["platform"];
    const auto resolved=take(cps::resolve(loaded,{"cx-model:cx-model@Release","cx-tensor:cx-tensor@Release","cx-gpui:cx-gpui@Release"},options));
    const auto arguments=take(cps::native_arguments(resolved.usage,"cxc"));
    require(contains(arguments["compile"],"-I"+u8(prefix/"include")) && contains(arguments["compile"],"-I"+u8(prefix/"include/cx-model-compat")) &&
        contains(arguments["compile"],"-DNOMINMAX") && contains(arguments["compile"],"-std=c++23"),
        "installed public include mappings, language-map definitions and features reach the actual backend adapter");
    require(contains(arguments["link"],u8(prefix/"lib/libcx-tensor.a")) && contains(arguments["link"],u8(prefix/"lib/libcx-core.a")) &&
        contains(arguments["link"],u8(prefix/"lib/libcx-model.a")) && contains(arguments["link"],"-lX11"),
        "real archive names, Core dependency and manifest-selected GPUI native link arguments reach argv");
    const auto relocated=fs::absolute(root/"work/cps-self-other-prefix").lexically_normal();
    const auto moved=take(cps::resolve(packages(batch,relocated),{"cx-tensor:cx-tensor@Release"},options));
    require(std::find(moved.usage.includes.begin(),moved.usage.includes.end(),u8(relocated/"include"))!=moved.usage.includes.end() &&
        std::find(moved.usage.link_libraries.begin(),moved.usage.link_libraries.end(),u8(prefix/"lib/libcx-tensor.a"))==moved.usage.link_libraries.end(),
        "the same documents relocate through CPS prefix semantics without embedding the previous root");
    require(!tensor.contains("prefix") && tensor["x_cx_native"]["moduleBmiExported"]==false && !batch["limitations"].empty(),
        "native module source does not masquerade as a portable installed BMI");
}
void multiple_configurations(const Path& root,const Json& raw) {
    auto selected=mapping();
    for(auto& entry:selected["packages"]) {
        const auto artifact=entry["installedPath"].get<string>();
        Json debug={{"installedPath","debug/"+artifact}};
        debug["usage"]={{"compile_features",Json::array({"cxx_std_23"})}};
        debug["usage"]["definitions"]={{"cpp",{{"CX_SELF_DEBUG","1"}}}};
        entry["configurations"]=Json::object();
        entry["configurations"]["Release"]={{"installedPath",artifact}};
        entry["configurations"]["Debug"]=std::move(debug);
    }
    const auto batch=take(cps::export_workspace_installation(raw,selected));
    const auto prefix=fs::absolute(root/"work/cps-self-config-prefix").lexically_normal();
    auto loaded=packages(batch,prefix);
    cps::ResolveOptions options; options.preferences={"Debug"}; options.target=selected["platform"];
    const auto resolved=take(cps::resolve(loaded,{"cx-tensor:cx-tensor@Debug"},options));
    require(std::find(resolved.usage.link_libraries.begin(),resolved.usage.link_libraries.end(),u8(prefix/"debug/lib/libcx-tensor.a"))!=resolved.usage.link_libraries.end() &&
        std::find(resolved.usage.link_libraries.begin(),resolved.usage.link_libraries.end(),u8(prefix/"debug/lib/libcx-core.a"))!=resolved.usage.link_libraries.end() &&
        std::find(resolved.usage.definitions.begin(),resolved.usage.definitions.end(),"CX_SELF_DEBUG=1")!=resolved.usage.definitions.end(),
        "Debug tensor and same-configuration Core consume their explicitly mapped artifacts/definitions");
    const auto& document=batch["files"]["lib/cps/cx-core/cx-core.cps"];
    require(document["configurations"][0]=="Release","explicit preferred installed configuration precedes map-key order");
    auto windows=selected; windows["platform"]["kernel"]="windows";
    windows["packages"]["cx-gpui"]["nativeTarget"]="windows-x64-gnu";
    const auto windows_batch=take(cps::export_workspace_installation(raw,windows));
    cps::ResolveOptions windows_options; windows_options.preferences={"Release"}; windows_options.target=windows["platform"];
    const auto windows_use=take(cps::resolve(packages(windows_batch,prefix),{"cx-gpui:cx-gpui@Release"},windows_options));
    const auto windows_args=take(cps::native_arguments(windows_use.usage,"cxc"));
    require(contains(windows_args["link"],"-luser32") && contains(windows_args["link"],"-ld2d1"),
        "Windows GNU installation preserves link arguments from that actual selected native target");
}
void explicit_unsupported(const Path& root,const Json& raw) {
    auto selected=mapping(); selected["packages"]["cx-tensor"].erase("dependencyMappings");
    require(!cps::export_workspace_installation(raw,selected),"workspace dependency visibility/reference cannot be guessed");
    selected=mapping(); selected["packages"]["cx-tensor"]["dependencyMappings"]["cx-core"]["reference"]="not-selected:not-selected";
    require(!cps::export_workspace_installation(raw,selected),"a dependency cannot name an invented package outside this installed batch");
    selected=mapping(); selected["packages"]["cx-gpui"].erase("nativeTarget");
    require(!cps::export_workspace_installation(raw,selected),"GPUI selected platform link arguments cannot be silently dropped");
    selected=mapping(); selected["packages"]["cx-model"]["includePaths"].erase("examples/core-next/compat");
    require(!cps::export_workspace_installation(raw,selected),"Model's actual JSON compatibility include root needs its own explicit installed mapping");
    selected=mapping(); selected["packages"]["cx-core"]["installedPath"]="../elsewhere/libcx-core.a";
    require(!cps::export_workspace_installation(raw,selected),"installed binary paths cannot escape the relocatable prefix");
    selected=mapping(); selected["packages"]["cx-core"]["usage"]={{"cpp_module_metadata","pretend.bmi"}};
    require(!cps::export_workspace_installation(raw,selected),"unsupported BMI export cannot create a false usable module");
    selected=mapping(); selected["packages"]["cx-core"]["manifest"]="../cx.toml";
    require(!cps::export_workspace_installation(root,selected),"manifest selection is confined to the explicit workspace");
    selected=mapping(); auto mismatch=raw; mismatch["cx-core"]["package"]["name"]="another-core";
    require(!cps::export_workspace_installation(mismatch,selected),"manifest identity cannot be replaced by a mapping alias");
}
}
int main(int argc,char** argv) {
    if(argc!=2) { std::cerr<<"usage: cps-workspace-export-unit CX_WORKSPACE_ROOT\n"; return 2; }
    try {
        const auto root=fs::absolute(path(argv[1])).lexically_normal();
        const auto raw=manifests(root,mapping());
        actual_self_closure(root,raw); multiple_configurations(root,raw); explicit_unsupported(root,raw); return 0;
    } catch(const std::exception& failure) { std::cerr<<failure.what()<<'\n'; return 1; }
}
