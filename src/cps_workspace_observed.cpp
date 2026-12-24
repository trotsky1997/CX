// SPDX-License-Identifier: Apache-2.0
#include "cps_workspace_export.hpp"
#include "cps_native_install_runtime.hpp"
#include "cps_multi_configuration_artifacts.hpp"
#include <set>

namespace cx::cps {
Result<Json> observe_workspace_installation(const Json& workspace_export,const Json& mapping,
                                            const Json& artifacts,const Path& prefix) {
    const auto fail=[](string message)->Result<Json> {
        return std::unexpected(Error{"cps-workspace-observation",std::move(message),{}});
    };
    try {
        if(workspace_export.value("format",string{})!="cx-cps-workspace-export/1" ||
           !mapping.contains("nativeLayout") || !mapping.at("nativeLayout").is_object() || prefix.empty())
            return fail("Observed workspace export requires nativeLayout and an explicit installation prefix");
        auto native=mapping.at("nativeLayout");
        if(native.value("format",string{})!="cx-cps-native-package-layout/1" ||
           !native.contains("packages") || !native.at("packages").is_array())
            return fail("nativeLayout must use cx-cps-native-package-layout/1");
        std::map<string,string> descriptors;
        for(const auto& package:workspace_export.at("packages"))
            descriptors.emplace(package.at("name").get<string>(),package.at("descriptor").get<string>());
        std::set<string> selected;
        for(auto& package:native["packages"]) {
            const auto name=package.at("package").get<string>();
            const auto found=descriptors.find(name);
            if(found==descriptors.end() || !selected.insert(name).second)
                return fail("Native layout names an absent or repeated exported workspace package: "+name);
            if(package.at("descriptor")!=found->second)
                return fail("Native layout descriptor differs from the workspace export: "+name);
            auto description=workspace_export.at("files").at(found->second);
            if(description.at("version")!=package.at("version"))
                return fail("Native layout version differs from the public workspace package: "+name);
            description.erase("configurations"); description.erase("configuration");
            package["description"]=std::move(description);
        }
        if(selected.size()!=descriptors.size())
            return fail("Observed workspace export requires a native layout for every selected package");
        const auto source_base=workspace_export.contains("workspaceRoot")
            ?path(workspace_export.at("workspaceRoot").get<string>()):Path{};
        auto layouts=native_package_layout_input(native,prefix,source_base);
        if(!layouts) return std::unexpected(layouts.error());
        for(auto& package:native["packages"]) for(const auto& layout:*layouts) if(package.at("package")==layout.package) {
            if(!layout.source_root.empty()) package["sourceRoot"]=u8(layout.source_root);
            package["description"]=layout.description;
            package.erase("publicHeaders");
            package["publicFiles"]=Json::array();
            for(const auto& file:layout.public_files) {
                Json entry{{"source",u8(file.source.is_absolute()?file.source:layout.source_root/file.source)},
                    {"destination",file.destination.generic_string()},{"component",file.component},
                    {"kind",file.kind==NativePublicFileKind::header?"header":file.kind==NativePublicFileKind::metadata?"metadata":"generated"}};
                if(file.include_directory) entry["includeDirectory"]=file.include_directory->generic_string();
                package["publicFiles"].push_back(std::move(entry));
            }
            if(package.contains("modules")) for(std::size_t index=0;index<layout.modules.size();++index)
                if(layout.modules[index].expected_observed_path)
                    package["modules"][index]["source"]=u8(*layout.modules[index].expected_observed_path);
        }
        const auto exports=export_native_report_batch(*layouts,artifacts);
        auto runtime=native_install_runtime_plans(*layouts,exports,artifacts);
        if(!runtime) return std::unexpected(runtime.error());
        auto result=workspace_export;
        result["installationPlans"]=Json::array();
        for(const auto& package:exports) {
            for(const auto& document:package.documents) result["files"][u8(document.destination)]=document.document;
            result["installationPlans"].push_back(package.install_manifest);
        }
        result["runtimePlans"]=Json::array();
        for(const auto& stage:*runtime) {
            Json files=Json::array();
            for(const auto& file:stage.plan.files)
                files.push_back({{"source",u8(file.source)},{"destination",u8(file.destination)}});
            result["runtimePlans"].push_back({{"node",stage.node},{"configuration",stage.configuration},
                {"sourceConfiguration",stage.source_configuration},{"files",files},{"copied",false}});
        }
        result["nativeLayout"]=std::move(native);
        result["artifactObservation"]={{"source",artifacts.empty()?"explicit-public-files":
            artifacts.value("format",string{})=="cx-build-artifact-reports/1"?"completed-native-build-reports":"completed-native-build"},{"materializedArtifacts",false},
            {"executed",false},{"runtimeRelations","observed-native-graph-and-resolved-cps"}};
        return result;
    } catch(const std::exception& failure) { return fail(failure.what()); }
}
}
