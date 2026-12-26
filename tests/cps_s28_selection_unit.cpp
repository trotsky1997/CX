// SPDX-License-Identifier: Apache-2.0
#include "cps.hpp"
#include <stdexcept>
#include <iostream>
using namespace cx;
using namespace cx::cps;

int main() {
    unsigned cases=0;
    auto check=[&](bool ok,const char* label){if(!ok)throw std::runtime_error(label);++cases;};
    auto invalid=[&](const auto& result,const string& code,const char* label){check(!result&&result.error().code==code,label);};
    Package app;
    app.name="App";app.version="1";app.descriptor="/fixture/App.cps";app.prefix="/fixture";
    app.configurations={"Debug","Release"};app.default_components={"entry"};
    app.requirements["Dep"]={{"version",">=1.0"},{"components",Json::array({"api"})}};
    app.components={
        {"entry",{{"type","interface"},{"requires",Json::array({":left@@",":right@@"})}}},
        {"left",{{"type","interface"},{"requires",Json::array({"Dep:api@Debug"})}}},
        {"right",{{"type","interface"},{"link_requires",Json::array({"Dep:api@Debug"})}}}
    };
    Package wrong;
    wrong.name="Dep";wrong.version="2.0";wrong.descriptor="/fixture/arm/Dep.cps";wrong.prefix="/fixture/arm";
    wrong.platform={{"isa","aarch64"},{"kernel","linux"}};
    wrong.components={{"api",{{"type","archive"},{"includes",Json::array({"@prefix@/include"})},
        {"configurations",{{"Debug",{{"location","@prefix@/lib/debug.a"}}},
                           {"Release",{{"location","@prefix@/lib/release.a"}}}}}}}};
    Package good=wrong;
    good.platform["isa"]="AMD64";good.descriptor="/fixture/x64/Dep.cps";good.prefix="/fixture/x64";
    ResolveOptions options;options.target={{"isa","x86_64"},{"kernel","Linux"}};
    const auto selected=resolve({app,wrong,good},{"App:entry@Debug","App:entry@Debug"},options);
    check(bool(selected),"selected graph");
    check(selected->selected.size()==4 && selected->selected.back()["descriptor"]=="/fixture/x64/Dep.cps","actual eligible x64 candidate");
    check(selected->selected.back()["compile"]==true && selected->selected.back()["link"]==true,"combined role propagation");
    check(selected->usage.link_libraries==Strings{"/fixture/x64/lib/debug.a"},"actual configuration link path");
    check(selected->usage.includes==Strings{"/fixture/x64/include"},"actual include path");
    check(selected->work.component_selections==4 && selected->work.component_selection_reuses==4,"selection normalization and reuse");
    check(selected->work.platform_checks==3 && selected->work.platform_reuses==4,"platform metadata evaluated once per candidate");
    check(selected->work.reference_visits==6 && selected->work.dependency_edges==4,"actual graph work");
    auto arm=options;arm.target["isa"]="aarch64";
    auto arms=resolve({app,wrong,good},{"App:entry@Release"},arm);
    check(arms && arms->selected.back()["descriptor"]=="/fixture/arm/Dep.cps","explicit arm metadata not host");
    auto missing=options;missing.target=Json::object();
    invalid(resolve({app,wrong,good},{"App:entry@Debug"},missing),"platform.target_missing","no inferred target");
    missing.target={{"kernel","linux"},{"isa","x86_64"},{"c_runtime","gnu"}};
    invalid(resolve({app,wrong,good},{"App:entry@Debug"},missing),"platform.unsupported","legacy target key refused");
    auto runtime=good;runtime.platform["cpp_runtime_vendor"]="gnu";
    invalid(resolve({app,runtime},{"App:entry@Debug"},options),"platform.target_missing","required runtime not inferred");
    auto supplied=options;supplied.target["cpp_runtime_vendor"]="GNU";
    check(bool(resolve({app,runtime},{"App:entry@Debug"},supplied)),"explicit runtime metadata");
    auto invalid_preference=select_component(good,"api",{"RelWithDebInfo"}); invalid(invalid_preference,"ambiguous-configuration","no guessed configuration");
    auto preference=select_component(good,"api",{"Missing","Release","Debug"});
    check(preference && preference->configuration=="Release","explicit preference order");
    auto override=good;override.components["api"]["location"]="@prefix@/lib/default.a";
    override.components["api"]["configurations"]["Release"]["location"]=nullptr;
    invalid(select_component(override,"api",{},"Release"),"missing-location","null suppresses base location");
    invalid(select_component(good,"api",{},"Missing"),"configuration-not-found","unknown explicit configuration");
    auto repeat=options;repeat.limits.max_edges=5;
    invalid(resolve({app,wrong,good},{"App:entry@Debug","App:entry@Debug"},repeat),"cps-limit","work bound including reused selections");
    auto depth=options;depth.limits.max_depth=1;
    invalid(resolve({app,wrong,good},{"App:entry@Debug"},depth),"cps-limit","real depth limit");
    auto cyclic=app;cyclic.components["left"]["requires"]=Json::array({":entry@@"});
    invalid(resolve({cyclic,good},{"App:entry@Debug"},options),"cps-cycle","same configuration cycle");
    auto only=app;only.components["left"]["requires"]=Json::array();
    auto linkonly=resolve({only,good},{"App:entry@Debug"},options);
    check(linkonly && linkonly->selected.back()["compile"]==false && linkonly->selected.back()["link"]==true &&
        linkonly->usage.includes.empty() && linkonly->usage.link_libraries.size()==1,"link-only does not gain compile usage");
    auto undeclared=app;undeclared.requirements=Json::object();
    invalid(resolve({undeclared,good},{"App:entry@Debug"},options),"cps-requires","undeclared external dependency");
    auto version=app;version.requirements["Dep"]["version"]=">=3";
    invalid(resolve({version,good},{"App:entry@Debug"},options),"cps-missing-package","version unsatisfied");
    auto bad=options;bad.target={{"isa",7}};
    invalid(resolve({app,good},{"App:entry@Debug"},bad),"platform.type","malformed target even platform agnostic");
    check(bool(parse_component("App:core:headers@debug:asan")),"portable named coordinate");
    invalid(parse_component("App:core bad@debug"),"cps.invalid-component-reference","unsafe component characters");
    invalid(parse_component("App:core@bad.name"),"cps.invalid-component-reference","unsafe config characters");
    invalid(parse_component("App:core@@"),"cps.missing-current-configuration","same config missing context");
    std::cout<<"CPS_S28_SELECTION_UNIT_PASS cases="<<cases<<" selections="<<selected->work.component_selections
             <<" reuses="<<selected->work.component_selection_reuses<<" platformChecks="<<selected->work.platform_checks
             <<" platformReuses="<<selected->work.platform_reuses<<" references="<<selected->work.reference_visits
             <<" edges="<<selected->work.dependency_edges<<"\n";
}
