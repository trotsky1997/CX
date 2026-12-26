// SPDX-License-Identifier: Apache-2.0
#pragma once
#include "cps.hpp"
namespace cx {
inline bool cps_model_operation(std::string_view operation) {
    return operation=="inspect" || operation=="import" || operation=="resolve" ||
           operation=="export" || operation=="export-split" || operation=="capabilities";
}
inline void validate_cps_model_options(const Options& opt) {
    const auto& operation=opt.cps_operation;
    if(!cps_model_operation(operation))return;
    if(!opt.cps_artifacts.empty() || !opt.cps_installation.empty() || !opt.cps_runtime_destination.empty() ||
       !opt.cps_cmake_target.empty() || !opt.cps_cmake_prefix.empty() ||
       opt.cps_cmake_prefix_from_include!="." || !opt.catalog_snapshot.empty() ||
       (opt.catalog_registry!="all" && !opt.catalog_registry.empty()) || opt.force ||
       opt.cps_backend!="cxc")
        fail("cps-input","model-only CPS operations do not accept artifact, install, backend or execution options");
    if(operation!="resolve" && (!opt.cps_name.empty() || !opt.cps_version.empty() || opt.cps_exact ||
       !opt.cps_files.empty() || !opt.cps_paths.empty() || !opt.cps_prefixes.empty() ||
       !opt.target.empty() || !opt.cps_platform.empty() || opt.cps_language!="cpp"))
        fail("cps-input","target, version, language and candidate search are model resolve options");
    if(operation!="resolve" && operation!="import" &&
       (!opt.cps_components.empty() || !opt.cps_configuration.empty()))
        fail("cps-input","component/configuration selection requires resolve or import");
    if(operation=="capabilities") {
        if(!opt.cps_input.empty())fail("cps-input","capabilities requires no descriptor");
    }else if(operation=="resolve") {
        if(opt.cps_input.empty() && opt.cps_name.empty())
            fail("cps-input","resolve requires an explicit --from descriptor or --name");
        if((!opt.cps_paths.empty() || !opt.cps_prefixes.empty()) &&
           (!opt.cps_input.empty() || opt.cps_name.empty()))
            fail("cps-input","explicit named search requires --name without --from");
        if(opt.cps_input.empty() && opt.cps_files.empty() && opt.cps_paths.empty() && opt.cps_prefixes.empty())
            fail("cps-input","named CPS resolve requires explicit --package-file, --path or --prefix");
        if(opt.cps_exact && opt.cps_version.empty())
            fail("cps-input","--exact requires --version");
        if(!opt.target.empty() && !opt.cps_platform.empty())
            fail("cps-input","select one --target or explicit --platform descriptor");
    }else {
        if(opt.cps_input.empty())fail("cps-input","an explicit local --from file is required");
        if(operation=="import" && (opt.cps_components.size()>1 ||
           (opt.cps_components.empty() && !opt.cps_configuration.empty())))
            fail("cps-input","import accepts one component and its optional configuration");
    }
}
inline Strings cps_model_requested_components(const Options& opt,const string& name) {
    auto requested=opt.cps_components.empty()?Strings{name}:opt.cps_components;
    for(auto& component:requested){
        if(component.empty())fail("cps-input","empty requested CPS component");
        if(component.starts_with(':'))component=name+component;
        else if(component.find(':')==string::npos) {
            auto at=component.find('@');
            if(component.substr(0,at)!=name)component=name+":"+component;
        }
        if(!opt.cps_configuration.empty() && component.find('@')==string::npos)
            component+="@"+opt.cps_configuration;
    }
    return requested;
}
} // namespace cx
