// SPDX-License-Identifier: Apache-2.0
#include "cps_package_module_delivery.hpp"
#include <algorithm>
#include <set>
namespace cx::cps {
Result<PackageModuleDelivery> package_module_delivery(
    const NativePackageLayout& layout,const Json& report,InstallManifestOptions& install) {
    const auto fail=[](string message)->Result<PackageModuleDelivery> {
        return std::unexpected(Error{"cps-package-modules",std::move(message),{}});
    };
    if(layout.modules.empty()) return PackageModuleDelivery{};
    try {
        bmi_delivery::ModuleDeliveryRequest request;
        request.package=layout.package; request.version=layout.version; request.prefix=layout.prefix;
        request.modules=layout.modules;
        auto delivered=bmi_delivery::deliver_native_modules(request,report);
        if(!delivered) return std::unexpected(delivered.error());
        PackageModuleDelivery result;
        struct Group { Json identity,modules=Json::array(); Strings files; std::vector<Json> sources; };
        std::map<std::pair<string,string>,Group> groups;
        for(const auto& item:delivered->install_mappings) {
            if(item.kind!=native_modules::FileKind::prebuilt_bmi || item.identity.compiler!="msvc" ||
               item.identity.bmi_format!="ifc" || item.requirements.header_unit)
                return fail("Normal installed module consumption currently supports explicit MSVC named/partition IFC materials");
            if(!layout.description.at("components").contains(item.component))
                return fail("Module delivery names an undeclared CPS component: "+item.component);
            const auto& identity=item.identity.extra;
            if(!identity.contains("toolset") || !identity.contains("crt") ||
               !identity.at("toolset").is_string() || !identity.at("crt").is_string())
                return fail("Installed IFC identity must explicitly include toolset and crt");
            const auto configuration=std::find_if(layout.configurations.begin(),layout.configurations.end(),
                [&](const PackageConfigurationLayout& selected) {
                    return selected.configuration==item.configuration && selected.source_configuration==item.source_configuration;
                });
            if(configuration==layout.configurations.end()) return fail("IFC mapping does not match a declared package configuration");
            if(!item.observed_record.contains("abi") || !item.observed_record.at("abi").is_object())
                return fail("Installed IFC requires the actual producer's structured MSVC ABI record");
            if(item.observed_record.value("package",string{})!=layout.package ||
               item.observed_record.value("version",string{})!=layout.version)
                return fail("IFC observation does not belong to the explicitly installed package/version");
            const auto& abi=item.observed_record.at("abi");
            if(abi.value("family",string{})!="msvc" || abi.value("toolsetVersion",string{})!=identity.at("toolset").get<string>() ||
               abi.value("runtime",string{})!=identity.at("crt").get<string>() || abi.value("configuration",string{})!=item.source_configuration)
                return fail("IFC producer ABI differs from its declared toolset, CRT or source configuration");
            auto& group=groups[{item.component,item.configuration}];
            Json current{{"target",item.identity.target},{"compiler","msvc"},{"toolset",identity.at("toolset")},
                {"crt",identity.at("crt")},{"configuration",item.configuration}};
            if(!group.identity.is_null() && group.identity!=current) return fail("One component/configuration cannot mix IFC identities");
            group.identity=std::move(current);
            auto imports=item.observed_record.value("imports",item.requirements.imported_modules);
            if(!item.requirements.imported_modules.empty()) {
                auto declared=item.requirements.imported_modules,observed=imports;
                std::sort(declared.begin(),declared.end()); std::sort(observed.begin(),observed.end());
                if(declared!=observed) return fail("Declared installed module imports differ from the observed producer");
            }
            group.modules.push_back({{"name",item.module_name},{"ifc",item.cps_location},{"abi",abi},
                {"kind",item.module_name.find(':')==string::npos?"named":"partition"},{"imports",imports}});
            group.files.push_back(item.destination.generic_string()); group.sources.push_back(item.observed_record);
            install.artifacts.push_back({item.observed_path,item.destination,"module",item.component});
            auto& attributes=result.configuration_components[item.configuration][item.component];
            const auto append=[&](const char* field,const Strings& values) {
                if(values.empty()) return;
                if(!attributes.contains(field)) attributes[field]=Json::array();
                for(const auto& value:values)
                    if(std::find(attributes[field].begin(),attributes[field].end(),Json(value))==attributes[field].end())
                        attributes[field].push_back(value);
            };
            append("compile_features",item.requirements.compile_features);
            append("compile_flags",item.requirements.compile_flags);
            append("includes",item.requirements.includes);
            for(const auto& definition:item.requirements.compile_definitions) {
                const auto split=definition.find('=');
                const auto name=definition.substr(0,split);
                if(name.empty()) return fail("Module compile definition requires a name");
                const Json value=split==string::npos?Json(nullptr):Json(definition.substr(split+1));
                auto& definitions=attributes["definitions"]["cpp"];
                if(definitions.contains(name) && definitions.at(name)!=value) return fail("Installed module definitions conflict");
                definitions[name]=value;
            }
        }
        std::set<Path> metadata_paths;
        for(auto& [key,group]:groups) {
            const auto& [component,configuration]=key;
            const auto found=layout.module_metadata_destinations.find(component+"@"+configuration);
            if(found==layout.module_metadata_destinations.end() || found->second.empty() || found->second.has_root_path())
                return fail("Each IFC component/configuration requires an explicit metadataDestination");
            for(const auto& part:found->second) if(part=="." || part=="..") return fail("Module metadata destination cannot traverse the prefix");
            if(!metadata_paths.insert(found->second).second) return fail("Module metadata destinations collide");
            const auto spelling="@prefix@/"+found->second.generic_string();
            auto& attributes=result.configuration_components[configuration][component];
            attributes["cpp_module_metadata"]={{"path",spelling},{"identity",group.identity}};
            attributes["file_sets"]=Json::array({{{"type","embeds"},{"root","@prefix@"},{"files",group.files}}});
            attributes["x_cx_module_format"]="msvc-ifc";
            result.metadata.push_back({found->second,{{"format","cx-cps-msvc-modules/1"},
                {"modules",std::move(group.modules)}},std::move(group.sources)});
        }
        return result;
    } catch(const std::exception& failure) { return fail(failure.what()); }
}
}
