// SPDX-License-Identifier: Apache-2.0
#include "cps_self_public_layout.hpp"
#include "cps_workspace_export.hpp"
#include "cps_install_delivery.hpp"
#include "cps_multi_configuration_artifacts.hpp"
#include <stdexcept>
namespace cx::cps {
std::vector<PackageLayoutExport> plan_self_public_layout(
    const std::map<string,Json>& manifests,const Json& workspace,const Json& artifact_report) {
    if(!workspace.is_object() || !workspace.contains("packages") || !workspace.at("packages").is_object() ||
       workspace.at("packages").size()!=manifests.size() || !workspace.contains("nativeLayout") ||
       !workspace.contains("prefix") || !workspace.at("prefix").is_string())
        throw std::invalid_argument("Self public layout needs the explicit complete package map, nativeLayout and prefix");
    const auto prefix=path(workspace.at("prefix").get<string>());
    if(!prefix.is_absolute()) throw std::invalid_argument("Self public layout prefix must be absolute");
    Json inputs=Json::object();
    for(const auto& [name,manifest]:manifests) {
        if(!workspace.at("packages").contains(name))
            throw std::invalid_argument("Self public layout has no mapping for actual package "+name);
        inputs[name]=manifest;
    }
    auto exported=export_workspace_installation(inputs,workspace);
    if(!exported) throw std::invalid_argument(exported.error().message);
    if(workspace.contains("workspaceRoot")) (*exported)["workspaceRoot"]=workspace.at("workspaceRoot");
    auto observed=observe_workspace_installation(*exported,workspace,artifact_report,prefix);
    if(!observed) throw std::invalid_argument(observed.error().message);
    auto layouts=native_package_layout_input(observed->at("nativeLayout"),prefix);
    if(!layouts) throw std::invalid_argument(layouts.error().message);
    return export_native_report_batch(*layouts,artifact_report);
}
}
