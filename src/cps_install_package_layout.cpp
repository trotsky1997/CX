// SPDX-License-Identifier: Apache-2.0
#include "cps_install_package_layout.hpp"
#include "cps_native_resource_delivery.hpp"
#include "cps_native_resource_report.hpp"
#include "cps_native_header_layout.hpp"
#include "cps_appendix_export.hpp"
#include "cps_package_module_delivery.hpp"

#include <algorithm>
#include <cctype>
#include <map>
#include <set>
#include <stdexcept>
#include <utility>

namespace cx::cps {
namespace {

[[noreturn]] void invalid_layout(const string& message) {
    throw std::invalid_argument(message);
}

string path_text(const Path& path) {
    auto value = path.generic_u8string();
    return string(value.begin(), value.end());
}

template<class R>
auto take_result(R result, const string& operation) {
    if(!result) invalid_layout(operation+": "+result.error().message);
    return std::move(*result);
}

string required_string(const Json& object, const char* key) {
    if (!object.is_object() || !object.contains(key) || !object.at(key).is_string())
        invalid_layout(string("Missing string: ") + key);
    auto value = object.at(key).get<string>();
    if (value.empty()) invalid_layout(string("Empty string: ") + key);
    return value;
}

bool identifier(const string& value) {
    if (value.empty()) return false;
    for (unsigned char c : value)
        if (!(std::isalnum(c) || c == '_' || c == '-' || c == '.')) return false;
    return value != "." && value != "..";
}

Path relative_destination(const Path& path) {
    const auto spelling = path_text(path);
    // Reject foreign separators and drive spellings on every host.
    if (spelling.empty() || spelling.find('\\') != string::npos ||
        spelling.find(':') != string::npos || path.is_absolute() || path.has_root_path())
        invalid_layout("Expected a prefix-relative destination: " + spelling);
    for (const auto& part : path)
        if (part == "..") invalid_layout("Parent traversal in destination: " + spelling);
    auto normalized = path.lexically_normal();
    if (normalized.empty() || normalized == "." || normalized.filename().empty())
        invalid_layout("Expected a file destination: " + spelling);
    return normalized;
}

string cps_type(const string& kind) {
    if (kind == "static") return "archive";
    if (kind == "shared") return "dylib";
    if (kind == "app" || kind == "executable" || kind == "tool") return "executable";
    invalid_layout("Unsupported native artifact kind: " + kind);
}

using ReportKey = std::pair<string, string>;

Json append_usage(Json base,const Json& extra,const string& field) {
    if(base.is_null()) return extra;
    if(base.is_array() && extra.is_array()) {
        for(const auto& value:extra)
            if(std::find(base.begin(),base.end(),value)==base.end()) base.push_back(value);
        return base;
    }
    if(base.is_object() && extra.is_object()) {
        for(const auto& [key,value]:extra.items()) base[key]=append_usage(base.value(key,Json{}),value,field);
        return base;
    }
    if(field=="includes" && base.is_object() && extra.is_array()) {
        base["cpp"]=append_usage(base.value("cpp",Json{}),extra,field); return base;
    }
    if(field=="includes" && base.is_array() && extra.is_object())
        return append_usage(Json{{"cpp",std::move(base)}},extra,field);
    if(base!=extra) invalid_layout("Conflicting public module usage: "+field);
    return base;
}

} // namespace

std::vector<PackageLayoutExport> export_native_package_layouts(
    const std::vector<NativePackageLayout>& packages, const Json& input_report) {
    const Json& artifact_report=input_report.contains("artifactReport")?input_report.at("artifactReport"):input_report;
    const bool report_required=std::any_of(packages.begin(),packages.end(),[](const NativePackageLayout& package) {
        return !package.modules.empty() || !package.resources.empty() || std::any_of(package.configurations.begin(),package.configurations.end(),
            [](const PackageConfigurationLayout& selected) { return !selected.artifacts.empty(); });
    });
    if ((report_required || !artifact_report.empty()) && (required_string(artifact_report, "format") != "cx-build-artifacts/1" ||
        required_string(artifact_report, "status") != "produced" ||
        !artifact_report.contains("ok") || artifact_report.at("ok") != true ||
        !artifact_report.contains("artifacts") || !artifact_report.at("artifacts").is_array()))
        invalid_layout("Expected a successful native artifact report");

    std::map<ReportKey, Json> observed;
    for (const auto& artifact : artifact_report.value("artifacts",Json::array())) {
        const auto configuration = required_string(artifact, "configuration");
        const auto node = required_string(artifact, "node");
        if (!observed.emplace(ReportKey{configuration, node}, artifact).second)
            invalid_layout("Ambiguous native artifact: " + node);
    }

    std::vector<PackageLayoutExport> exports;
    std::set<string> package_names;
    std::map<string, std::set<string>> destinations_by_prefix;
    for (const auto& package : packages) {
        if (!identifier(package.package) || package.version.empty() || package.prefix.empty() ||
            !package_names.insert(package.package).second)
            invalid_layout("Invalid or duplicate package: " + package.package);
        auto descriptor = relative_destination(package.descriptor);
        if (descriptor.filename() != Path(package.package + ".cps"))
            invalid_layout("Descriptor filename must match the package name");
        auto& destinations = destinations_by_prefix[path_text(package.prefix.lexically_normal())];
        if (!destinations.insert(path_text(descriptor)).second)
            invalid_layout("Duplicate output destination: " + path_text(descriptor));

        Json master = package.description;
        if (required_string(master, "name") != package.package ||
            required_string(master, "version") != package.version ||
            !master.contains("components") || !master.at("components").is_object())
            invalid_layout("CPS description does not match package");
        required_string(master, "cps_version");
        if (master.contains("configuration") || master.contains("configurations"))
            invalid_layout("Expected an unsplit CPS description");
        master.erase("prefix");
        master["cps_path"]="@prefix@/"+path_text(descriptor.parent_path());

        std::vector<PackageConfigurationLayout> configurations = package.configurations;
        std::sort(configurations.begin(), configurations.end(), [](const auto& a, const auto& b) {
            return a.configuration < b.configuration;
        });
        std::set<string> names;
        std::set<string> source_names;
        std::map<string, string> component_types;
        std::optional<string> observed_target;
        std::set<string> expected_components;
        std::vector<PackageLayoutDocument> appendices;
        InstallManifestOptions install;
        install.package = package.package;
        install.version = package.version;
        install.prefix = package.prefix;
        install.descriptor = descriptor;
        auto modules=take_result(package_module_delivery(package,artifact_report,install),"Observed module delivery");
        const auto resources=native_resource_deliveries(package.resources,artifact_report);
        const auto resource_report=native_resource_report(resources);
        Json resource_layout=Json::array();
        for(const auto& [owner,deliveries]:resource_report.components) {
            for(const auto& delivery:deliveries) {
                Json files=Json::array();
                for(const auto& copy:delivery.copies) files.push_back({{"source",path_text(copy.original_source)},{"destination",path_text(copy.destination)}});
                const auto state=delivery.state==ResourceDeliveryState::complete?"complete":delivery.state==ResourceDeliveryState::failed?"failed":"unavailable";
                resource_layout.push_back({{"package",owner.first},{"component",owner.second},
                    {"configuration",delivery.binding.configuration},{"target",delivery.binding.target},
                    {"state",state},{"diagnostic",delivery.diagnostic},{"files",std::move(files)}});
            }
        }
        Json public_headers=Json::object();
        for(const auto& delivery:resources)
            if(!master.at("components").contains(delivery.binding.component))invalid_layout("Resource names an undeclared component");
        append_native_resource_artifacts(install,resources);
        for(const auto& document:modules.metadata)
            if(!destinations.insert(path_text(relative_destination(document.destination))).second)
                invalid_layout("Module metadata destination collides with another installed output");
        for(const auto& file:install.artifacts)
            if(!destinations.insert(path_text(relative_destination(file.destination))).second)
                invalid_layout("IFC destination collides with another installed output");
        if(!package.public_files.empty()) {
            auto files=take_result(native_file_set_plan({package.package,package.source_root,package.prefix,package.public_files}),
                                   "Explicit public files");
            const auto headers=take_result(native_header_layout(files),"Public header layout");
            for(const auto& [component,entries]:headers.components) {
                auto& rows=public_headers[component];rows=Json::array();
                for(const auto& entry:entries) rows.push_back({{"logical",entry.logical},{"destination",path_text(entry.resolved.lexically_relative(package.prefix))}});
            }
            for(const auto& [component,usage]:files.component_usage.items()) {
                if(!master.at("components").contains(component)) invalid_layout("Public file names an undeclared component: "+component);
                auto& declaration=master["components"][component];
                if(!declaration.contains("includes")) declaration["includes"]=Json::array();
                auto* includes=&declaration["includes"];
                if(includes->is_object()) {
                    if(!includes->contains("cpp")) (*includes)["cpp"]=Json::array();
                    includes=&(*includes)["cpp"];
                }
                if(!includes->is_array()) invalid_layout("Public includes require a string array or cpp language array");
                for(const auto& directory:usage.at("includes"))
                    if(std::find(includes->begin(),includes->end(),directory)==includes->end()) includes->push_back(directory);
            }
            for(const auto& file:files.copies) {
                if(!master.at("components").contains(file.component)) invalid_layout("Public file component is undeclared: "+file.component);
                if(!destinations.insert(path_text(file.destination)).second)
                    invalid_layout("Duplicate public file destination: "+path_text(file.destination));
                const string kind=file.kind==NativePublicFileKind::header?"header":
                    file.kind==NativePublicFileKind::metadata?"metadata":"generated";
                install.artifacts.push_back({file.source,file.destination,kind,file.component});
                auto& declaration=master["components"][file.component];
                if(!declaration.contains("file_sets")) declaration["file_sets"]=Json::array();
                if(!declaration["file_sets"].is_array()) invalid_layout("Component file_sets must be an array");
                declaration["file_sets"].push_back({{"type",file.kind==NativePublicFileKind::header?"includes":"embeds"},
                    {"root","@prefix@"},{"files",Strings{path_text(file.destination)}}});
            }
        }
        if(configurations.empty()) {
            if(!package.modules.empty() || !package.runtime_stages.empty() || !package.resources.empty())
                invalid_layout("Module/runtime delivery requires explicit configurations");
            for(const auto& [component,declaration]:master.at("components").items())
                if(declaration.value("type",string{})!="interface" && declaration.value("type",string{})!="symbolic")
                    invalid_layout("A configuration-independent package can only export interface/symbolic components: "+component);
            auto document=take_result(export_package(master),"Interface-only CPS export");
            auto manifest=take_result(owning_manifest(take_result(installation_plan(install),"Public installation plan")),"Public manifest");
            manifest["documents"]=Json::array({{{"destination",path_text(descriptor)},{"kind","descriptor"}}});
            manifest["components"]=master.at("components");
        if(!public_headers.empty()) manifest["publicHeaders"]=public_headers;
        if(!resource_layout.empty()) manifest["resourceDelivery"]=resource_layout;
            manifest["artifactObservation"]={{"source","explicit-public-files"},{"buildRequired",false}};
            exports.push_back({package.package,package.prefix,std::move(manifest),{{descriptor,std::move(document),{}}}});
            continue;
        }

        for (const auto& config : configurations) {
            if (!identifier(config.configuration) || config.source_configuration.empty() ||
                !names.insert(config.configuration).second ||
                !source_names.insert(config.source_configuration).second)
                invalid_layout("Invalid or duplicate configuration");
            auto appendix_name = package.package + "@" + config.configuration + ".cps";
            auto appendix_path = descriptor.parent_path() / Path(appendix_name);
            if (!destinations.insert(path_text(appendix_path)).second)
                invalid_layout("Duplicate output destination: " + path_text(appendix_path));
            Json appendix = {{"name", package.package}, {"configuration", config.configuration},
                             {"components", Json::object()}};
            std::vector<Json> sources;
            std::set<string> components;
            for (const auto& binding : config.artifacts) {
                const auto found = observed.find({config.source_configuration, binding.node});
                if (found == observed.end()) invalid_layout("Unobserved native node: " + binding.node);
                const auto& artifact = found->second;
                if (required_string(artifact, "role") != "target" ||
                    required_string(artifact, "package") != package.package ||
                    required_string(artifact, "version") != package.version)
                    invalid_layout("Native artifact does not belong to the target package");
                const auto target=required_string(artifact,"target");
                if(!package.target.empty() && package.target!=target)
                    invalid_layout("Native artifact differs from the explicitly selected installation target");
                if(artifact_report.contains("target") && artifact_report.at("target")!=target)
                    invalid_layout("Target artifact differs from its completed report target");
                if(observed_target && *observed_target!=target)
                    invalid_layout("One installed package cannot mix native target identities");
                observed_target=target;
                if (artifact.contains("linkStatus") && artifact.at("linkStatus") != "produced" &&
                    artifact.at("linkStatus") != "linked" && artifact.at("linkStatus") != "success" &&
                    artifact.at("linkStatus") != "reused" && artifact.at("linkStatus")!="cached")
                    invalid_layout("Native artifact has an unsupported link status");
                const auto component = required_string(artifact, "component");
                if (!components.insert(component).second || !master.at("components").contains(component))
                    invalid_layout("Duplicate or undeclared component: " + component);
                const auto type = cps_type(required_string(artifact, "kind"));
                auto [it, inserted] = component_types.emplace(component, type);
                if (!inserted && it->second != type) invalid_layout("Component kind changes across configurations");
                auto destination = relative_destination(binding.destination);
                if (!destinations.insert(path_text(destination)).second)
                    invalid_layout("Duplicate artifact destination: " + path_text(destination));
                Path source(required_string(artifact, "path"));
                if (!source.is_absolute()) invalid_layout("Native artifact path must be absolute");
                appendix["components"][component] = {{"location", "@prefix@/" + path_text(destination)}};
                appendix["components"][component]["x_cx_native_target"]=target;
                appendix["components"][component]["x_cx_source_configuration"]=config.source_configuration;
                if(artifact.contains("abi")) appendix["components"][component]["x_cx_native_abi"]=artifact.at("abi");
                install.artifacts.push_back({source, destination, "component", component});
                const bool shared=required_string(artifact,"kind")=="shared";
                const bool windows=target.starts_with("windows-") ||
                    artifact.value("abi",Json::object()).value("family",string{})=="msvc";
                if(shared && windows && binding.link_destination.empty())
                    invalid_layout("Windows shared product requires an explicit import-library destination");
                if(!binding.link_destination.empty()) {
                    if(!shared || !artifact.contains("importLibrary") || !artifact.at("importLibrary").is_object())
                        invalid_layout("Link destination requires a separately observed shared-product import library");
                    const auto& companion=artifact.at("importLibrary");
                    if(companion.value("role",string{})!="import-library" ||
                       (companion.value("state",string{})!="produced" && companion.value("state",string{})!="reused") ||
                       !companion.contains("abi") || !artifact.contains("abi") || companion.at("abi")!=artifact.at("abi"))
                        invalid_layout("Import library lacks successful observation or the owning product ABI");
                    Path link_source(required_string(companion,"path"));
                    if(!link_source.is_absolute() || link_source.lexically_normal()==source.lexically_normal())
                        invalid_layout("Import library must be a separate absolute observed product");
                    const auto link_destination=relative_destination(binding.link_destination);
                    if(!destinations.insert(path_text(link_destination)).second)
                        invalid_layout("Duplicate import-library destination");
                    appendix["components"][component]["link_location"]="@prefix@/"+path_text(link_destination);
                    install.artifacts.push_back({link_source,link_destination,"link",component});
                }
                for(const auto& [kind,requested_destination]:binding.debug_destinations) {
                    const Json* selected=nullptr;
                    const auto debug_artifacts=artifact.value("debugArtifacts",Json::array());
                    for(const auto& debug:debug_artifacts) if(debug.value("kind",string{})==kind) {
                        if(selected) invalid_layout("Debug kind names more than one observed product");
                        selected=&debug;
                    }
                    if(!selected || (selected->value("state",string{})!="produced" && selected->value("state",string{})!="reused"))
                        invalid_layout("Requested debug product was not observed");
                    const auto debug_source=path(required_string(*selected,"path"));
                    if(!debug_source.is_absolute()) invalid_layout("Debug source must be an absolute observed product");
                    const auto debug_destination=relative_destination(requested_destination);
                    if(!destinations.insert(path_text(debug_destination)).second)
                        invalid_layout("Duplicate debug-product destination");
                    install.artifacts.push_back({debug_source,debug_destination,"debug",component});
                    appendix["components"][component]["x_cx_debug_artifacts"][kind]="@prefix@/"+path_text(debug_destination);
                }
                sources.push_back(artifact);
            }
            if(modules.configuration_components.contains(config.configuration))
                for(const auto& [component,attributes]:modules.configuration_components.at(config.configuration).items())
                    for(const auto& [field,value]:attributes.items()) {
                        const bool usage=field=="file_sets" || field=="includes" || field=="definitions" ||
                            field=="compile_features" || field=="compile_flags";
                        appendix["components"][component][field]=usage
                            ?append_usage(master.at("components").at(component).value(field,Json{}),value,field):value;
                    }
            std::sort(sources.begin(), sources.end(), [](const Json& a, const Json& b) {
                return a.at("component").get<string>() < b.at("component").get<string>();
            });
            if (appendices.empty()) expected_components = components;
            else if (components != expected_components) invalid_layout("Configurations have different native components");
            appendices.push_back({appendix_path, std::move(appendix), std::move(sources)});
        }
        for (auto it = master["components"].begin(); it != master["components"].end(); ++it) {
            auto type = component_types.find(it.key());
            if (type == component_types.end()) {
                if (!it.value().is_object() || !it.value().contains("type") ||
                    it.value().at("type") != "interface")
                    invalid_layout("Unbound non-interface component: " + it.key());
            } else {
                if (!it.value().is_object()) invalid_layout("Invalid component declaration");
                it.value()["type"] = type->second;
                it.value().erase("location");
                it.value().erase("link_location");
            }
        }

        // Supply actual configuration locations to the ordinary exporter so
        // artifact components satisfy its normal location requirements.
        master["configurations"]=Json::array();
        for(const auto& appendix:appendices) {
            const auto configuration=appendix.document.at("configuration").get<string>();
            master["configurations"].push_back(configuration);
            for(const auto& [component,attributes]:appendix.document.at("components").items()) {
                auto& declaration=master["components"][component];
                if(!declaration.contains("configurations")) declaration["configurations"]=Json::object();
                auto& selected=declaration["configurations"][configuration];
                if(selected.is_null()) selected=Json::object();
                if(!selected.is_object()) invalid_layout("Component configuration must be an object");
                for(const auto& [name,value]:attributes.items()) selected[name]=value;
            }
        }
        auto split = take_result(export_split_documents(master), "CPS split export");
        const auto master_name = package.package + ".cps";
        if (split.size() != appendices.size()+1 || !split.contains(master_name))
            invalid_layout("Unexpected split export for primary document");
        auto plan = take_result(installation_plan(install), "Installation plan");
        auto manifest = take_result(owning_manifest(plan), "Installation manifest");
        for(auto& file:manifest.at("files"))if(file.value("kind",string{})=="resource")
            for(const auto& delivery:resources)for(const auto& copy:delivery.copies)
                if(file.value("destination",string{})==path_text(copy.destination)) {
                    file["target"]=delivery.binding.target;
                    file["configuration"]=delivery.binding.configuration;
                }
        manifest["components"]=master.at("components");
        if(!public_headers.empty()) manifest["publicHeaders"]=public_headers;
        if(!resource_layout.empty()) manifest["resourceDelivery"]=resource_layout;
        manifest["configurations"]=master.at("configurations");
        PackageLayoutExport output{package.package, package.prefix, std::move(manifest), {}};
        output.documents.push_back({descriptor, std::move(split.at(master_name)), {}});
        for (auto& appendix : appendices) {
            const auto filename=path_text(appendix.destination.filename());
            if(!split.contains(filename)) invalid_layout("Missing exported configuration document");
            appendix.document=std::move(split.at(filename));
            output.documents.push_back(std::move(appendix));
        }
        for(auto& document:modules.metadata) output.documents.push_back(std::move(document));
        output.install_manifest["documents"]=Json::array();
        for(const auto& document:output.documents) {
            Json entry{{"destination",path_text(document.destination)},
                {"kind",document.document.value("format",string{})=="cx-cps-msvc-modules/1"?"module-metadata":"descriptor"}};
            if(document.document.contains("configuration")) entry["configuration"]=document.document.at("configuration");
            for(const auto& [key,destination]:package.module_metadata_destinations) if(destination==document.destination) {
                const auto split=key.rfind('@');
                entry["component"]=key.substr(0,split); entry["configuration"]=key.substr(split+1);
            }
            output.install_manifest["documents"].push_back(std::move(entry));
        }
        exports.push_back(std::move(output));
    }
    std::sort(exports.begin(), exports.end(), [](const auto& a, const auto& b) {
        return a.package < b.package;
    });
    return exports;
}

} // namespace cx::cps
