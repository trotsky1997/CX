// SPDX-License-Identifier: Apache-2.0
#include "cps_workspace_export.hpp"
#include "cps_public_components.hpp"
#include "manifest.hpp"
#include <algorithm>
#include <array>
#include <fstream>
#include <map>
#include <set>
#include <system_error>

namespace cx::cps {
namespace {
Error error(const string& message,const Path& source={}) { return {"cps-workspace-export",message,source}; }
bool text(const Json& value) { return value.is_string() && !value.get_ref<const string&>().empty() && value.get_ref<const string&>().find('\0')==string::npos; }
bool relative(const string& value) {
    if(value.empty() || value.find_first_of(":@\r\n")!=string::npos || value.find('\0')!=string::npos || value.front()=='/' || value.front()=='\\') return false;
    std::size_t begin=0;
    while(begin<value.size()) {
        const auto end=value.find_first_of("/\\",begin);
        const auto part=value.substr(begin,end==string::npos ? string::npos : end-begin);
        if(part.empty() || part=="." || part=="..") return false;
        if(end==string::npos) return true;
        begin=end+1;
    }
    return false;
}
string slash(string value) { std::replace(value.begin(),value.end(),'\\','/'); return value; }
Result<Json> settings(const Json& mapping) {
    if(!mapping.is_object() || (mapping.value("format",string{})!="cx-cps-workspace-installation/1" &&
       mapping.value("format",string{})!="cx-cps-native-self-public-layout/1") ||
        !mapping.contains("packages") || !mapping["packages"].is_object() || mapping["packages"].empty())
        return std::unexpected(error("Expected cx-cps-workspace-installation/1 with explicit packages"));
    if(mapping["packages"].size()>Limits{}.max_packages) return std::unexpected(error("Selected package count exceeds export limit"));
    if(!mapping.contains("platform") || !mapping["platform"].is_object() || !mapping["platform"].contains("kernel") ||
        !text(mapping["platform"]["kernel"]) || !mapping["platform"].contains("isa") || !text(mapping["platform"]["isa"]))
        return std::unexpected(error("Installed batch requires an explicit CPS platform with kernel and isa"));
    const auto directory=mapping.value("cpsDirectory",string("lib/cps"));
    if(!relative(directory)) return std::unexpected(error("cpsDirectory must be an ordinary relative install path"));
    return Json{{"directory",slash(directory)}};
}
Result<Json> configurations(const Json& entry,const Json& mapping) {
    if(entry.contains("configurations")) {
        if(!entry["configurations"].is_object() || entry["configurations"].empty())
            return std::unexpected(error("configurations must contain explicit installed configurations"));
        for(const auto& [name,value]:entry["configurations"].items())
            if(name.empty() || name.find_first_of("@:/\\\r\n")!=string::npos || !value.is_object())
                return std::unexpected(error("Configuration needs an ordinary name and installation object"));
        return entry["configurations"];
    }
    const auto name=entry.value("configuration",mapping.value("configuration",string{}));
    if(name.empty() || name.find_first_of("@:/\\\r\n")!=string::npos)
        return std::unexpected(error("Select an explicit installed configuration or configurations map"));
    return Json{{name,Json::object()}};
}
Result<void> apply_usage(Json& component,const Json& usage) {
    if(!usage.is_object()) return std::unexpected(error("usage must be a CPS usage object"));
    const std::set<string> lists{"compile_flags","compile_features","link_flags","link_features","link_libraries","link_languages"};
    for(const auto& [key,value]:usage.items()) {
        if(lists.contains(key)) {
            if(!value.is_array()) return std::unexpected(error("Explicit usage "+key+" must be a string array"));
            if(!component.contains(key)) component[key]=Json::array();
            if(!component[key].is_array()) return std::unexpected(error("Cannot append list usage to a non-list "+key));
            for(const auto& item:value) {
                if(!text(item)) return std::unexpected(error("Explicit usage "+key+" requires nonempty strings"));
                component[key].push_back(item);
            }
        } else if(key=="definitions") {
            if(!value.is_object()) return std::unexpected(error("definitions must be a CPS language map"));
            if(!component.contains(key)) component[key]=Json::object();
            for(const auto& [language,definitions]:value.items()) {
                if(!definitions.is_object()) return std::unexpected(error("definitions language entry must be a name/value map"));
                if(!component[key].contains(language)) component[key][language]=Json::object();
                for(const auto& [name,definition]:definitions.items()) {
                    if(name.empty() || (!definition.is_string() && !definition.is_null()))
                        return std::unexpected(error("definition must have a name and string/null value"));
                    component[key][language][name]=definition;
                }
            }
        } else return std::unexpected(error("Unsupported installed usage field: "+key));
    }
    return {};
}
Result<void> native_target(Json& manifest,const Json& entry,const Json& platform) {
    auto& native=manifest["native"];
    if(!native.contains("target") || native["target"].empty()) {
        if(entry.contains("nativeTarget")) return std::unexpected(error("nativeTarget is not declared by the selected manifest"));
        return {};
    }
    if(!native["target"].is_object() || !entry.contains("nativeTarget") || !text(entry["nativeTarget"]))
        return std::unexpected(error("Manifest native.target requires an explicit nativeTarget installation selection"));
    const auto name=entry["nativeTarget"].get<string>();
    if(name=="base") {
        for(const auto& [target,value]:native["target"].items()) {
            (void)value;
            if(target.starts_with(platform["kernel"].get<string>()+"-"))
                return std::unexpected(error("nativeTarget=base cannot discard a declared target for the installed platform"));
        }
        return {};
    }
    if(!name.starts_with(platform["kernel"].get<string>()+"-") || !native["target"].contains(name) || !native["target"][name].is_object())
        return std::unexpected(error("nativeTarget must name a declared target for the explicit platform kernel"));
    const auto& selected=native["target"][name];
    const auto kind=native.value("kind",string{});
    const bool opaque_tool=!entry.value("exportCompileUsage",true) && (kind=="app" || kind=="tool" || kind=="executable");
    for(const auto& [key,value]:selected.items()) {
        if(opaque_tool && ((key=="manifest" && value.is_string()) || (key=="stack-size" && value.is_number_integer()) ||
                         (key=="common" && value.is_object()))) continue;
        if(key!="link" || !value.is_array()) return std::unexpected(error("Unsupported selected native.target usage field: "+key));
        if(opaque_tool) {
            for(const auto& flag:value) if(!text(flag)) return std::unexpected(error("Selected target link arguments must be nonempty strings"));
            continue;
        }
        if(!native.contains("common")) native["common"]=Json::object();
        if(!native["common"].contains("link-flags")) native["common"]["link-flags"]=Json::array();
        if(!native["common"]["link-flags"].is_array()) return std::unexpected(error("native.common.link-flags must be a string array"));
        for(const auto& flag:value) {
            if(!text(flag)) return std::unexpected(error("Selected target link arguments must be nonempty strings"));
            native["common"]["link-flags"].push_back(flag);
        }
    }
    return {};
}
Result<void> merge_requirements(Json& destination,const Json& source) {
    for(const auto& [name,requirement]:source.items()) {
        if(!destination.contains(name)) { destination[name]=requirement; continue; }
        auto prior=destination[name], next=requirement;
        const auto prior_components=prior.value("components",Json::array());
        const auto next_components=next.value("components",Json::array());
        prior.erase("components"); next.erase("components");
        if(prior!=next) return std::unexpected(error("Package requirement cannot vary between configurations: "+name));
        for(const auto& component:next_components) {
            bool present=false;
            for(const auto& old:prior_components) if(old==component) present=true;
            if(!present) destination[name]["components"].push_back(component);
        }
    }
    return {};
}
}

Result<Json> export_workspace_installation(const Json& manifests,const Json& mapping) {
    try {
        auto options=settings(mapping);
        if(!options) return std::unexpected(options.error());
        if(!manifests.is_object()) return std::unexpected(error("Parsed manifests must be keyed by real package names"));
        std::map<string,Json> selected,configuration_maps;
        for(const auto& [name,entry]:mapping["packages"].items()) {
            auto identity=parse_component(name);
            if(!identity || !identity->component.empty() || identity->package!=name || !entry.is_object() ||
                !entry.contains("manifest") || !text(entry["manifest"]) || !manifests.contains(name) || !manifests[name].is_object())
                return std::unexpected(error("Select an explicit manifest for a real native package: "+name));
            const auto& manifest=manifests[name];
            if(!manifest.contains("package") || !manifest["package"].is_object() || manifest["package"].value("name",string{})!=name ||
                !manifest.contains("native") || !manifest["native"].is_object())
                return std::unexpected(error("Installation key differs from the selected native package.name: "+name));
            if(entry.contains("prefix") || entry.contains("cps_path") || entry.contains("descriptor"))
                return std::unexpected(error("Batch output derives relocatable descriptor paths from cpsDirectory and real package names"));
            auto configs=configurations(entry,mapping);
            if(!configs) return std::unexpected(configs.error());
            selected[name]=manifest; configuration_maps[name]=std::move(*configs);
        }
        Json result={{"format","cx-cps-workspace-export/1"},{"files",Json::object()},{"packages",Json::array()},{"limitations",Json::array()}};
        const auto directory=(*options)["directory"].get<string>();
        for(const auto& [name,manifest]:selected) {
            const auto& entry=mapping["packages"][name];
            const auto descriptor=directory+"/"+name+"/"+name+".cps";
            const auto cps_path="@prefix@/"+directory+"/"+name;
            Json description=Json::object(),component={{"configurations",Json::object()}},requirements=Json::object();
            Json config_names=Json::array();
            for(const auto& [configuration,overrides]:configuration_maps[name].items()) {
                auto install=entry;
                for(const auto& [key,value]:overrides.items()) {
                    if(key=="manifest" || key=="platform" || key=="prefix" || key=="cps_path" || key=="configurations")
                        return std::unexpected(error("Configuration may override installed usage, not package identity/platform: "+key));
                    install[key]=value;
                }
                if(install.contains("platform") && install["platform"]!=mapping["platform"])
                    return std::unexpected(error("One installed batch exports one explicit platform"));
                auto normalized=manifest;
                auto target=native_target(normalized,install,mapping["platform"]);
                if(!target) return std::unexpected(target.error());
                install["cps_path"]=cps_path; install["configuration"]=configuration;
                install["dependencyReferences"]=Json::object(); install["dependencyRequirements"]=Json::object();
                const auto declared=normalized.value("dependencies",Json::object());
                const auto mappings=install.value("dependencyMappings",Json::object());
                if(!declared.is_object() || !mappings.is_object()) return std::unexpected(error("Dependencies and dependencyMappings must be objects"));
                for(const auto& [alias,value]:mappings.items())
                    if(!declared.contains(alias)) return std::unexpected(error("Dependency mapping is not declared by the selected manifest: "+alias));
                for(const auto& [alias,original]:declared.items()) {
                    if(!mappings.contains(alias) || !mappings[alias].is_object() || !mappings[alias].contains("visibility") ||
                        !text(mappings[alias]["visibility"]))
                        return std::unexpected(error("Every installed dependency needs explicit visibility: "+name+" -> "+alias));
                    const auto& dependency=mappings[alias];
                    const auto visibility=dependency["visibility"].get<string>();
                    if(visibility=="PRIVATE") {
                        auto declaration=original.is_object()?original:Json::object();
                        declaration["visibility"]="PRIVATE"; normalized["dependencies"][alias]=std::move(declaration);
                        continue;
                    }
                    if(visibility!="PUBLIC" && visibility!="INTERFACE")
                        return std::unexpected(error("Batch installed closure currently supports PUBLIC/INTERFACE dependencies only: "+alias));
                    if(!dependency.contains("reference") || !text(dependency["reference"]))
                        return std::unexpected(error("Public installed dependency needs an explicit reference: "+alias));
                    const auto spelling=dependency["reference"].get<string>();
                    auto reference=parse_component(spelling,name,configuration);
                    if(!reference) return std::unexpected(reference.error());
                    if(!selected.contains(reference->package) || (!reference->component.empty() && reference->component!=reference->package))
                        return std::unexpected(error("Dependency must name an actual native component selected in this batch: "+spelling));
                    if(!reference->configuration.empty() && !configuration_maps[reference->package].contains(reference->configuration))
                        return std::unexpected(error("Dependency configuration is not exported: "+spelling));
                    auto declaration=original.is_object() ? original : Json::object();
                    declaration["visibility"]=visibility; normalized["dependencies"][alias]=std::move(declaration);
                    install["dependencyReferences"][alias]=spelling;
                    Json requirement=Json::object();
                    if(dependency.contains("version")) {
                        if(!text(dependency["version"])) return std::unexpected(error("Explicit dependency version must be nonempty"));
                        requirement["version"]=dependency["version"];
                    } else if(selected[reference->package]["package"].contains("version"))
                        requirement["version"]=selected[reference->package]["package"]["version"];
                    install["dependencyRequirements"][reference->package]=std::move(requirement);
                }
                auto exported=public_components(normalized,install);
                if(!exported) return std::unexpected(exported.error());
                if(description.empty()) {
                    description=*exported; description.erase("components"); description.erase("requires");
                    component["type"]=(*exported)["components"][name]["type"];
                }
                auto attributes=(*exported)["components"][name]; attributes.erase("type");
                if(install.contains("nativeTarget")) attributes["x_cx_native_target"]=install["nativeTarget"];
                if(install.contains("usage")) {
                    auto applied=apply_usage(attributes,install["usage"]);
                    if(!applied) return std::unexpected(applied.error());
                }
                component["configurations"][configuration]=std::move(attributes);
                config_names.push_back(configuration);
                auto merged=merge_requirements(requirements,exported->value("requires",Json::object()));
                if(!merged) return std::unexpected(merged.error());
            }
            const auto preferred=entry.value("configuration",mapping.value("configuration",string{}));
            if(!preferred.empty()) {
                if(!configuration_maps[name].contains(preferred)) return std::unexpected(error("Preferred installed configuration is not exported: "+preferred));
                Json ordered=Json::array({preferred});
                for(const auto& configuration:config_names) if(configuration!=preferred) ordered.push_back(configuration);
                config_names=std::move(ordered);
            }
            description["components"]={{name,component}};
            description["configurations"]=config_names;
            description["platform"]=mapping["platform"];
            if(!requirements.empty()) description["requires"]=std::move(requirements);
            description["x_cx_native"]={{"manifest",entry["manifest"]},{"nativeKind",manifest["native"]["kind"]},
                {"buildCpp",manifest["package"].value("cpp",Json{})},{"consumerCpp",manifest["package"].value("consumer-cpp",Json{})},
                {"declaredExports",manifest["package"].value("exports",Json::array())},
                {"moduleInterfaces",manifest["native"].value("module-interfaces",Json::object())},
                {"interface","installed-headers-and-artifact"},{"moduleBmiExported",false}};
            description["x_cx_native"]["moduleMetadataDeclared"]=false;
            for(const auto& [configuration,attributes]:component["configurations"].items()) {
                (void)configuration;
                if(attributes.contains("cpp_module_metadata")) description["x_cx_native"]["moduleMetadataDeclared"]=true;
            }
            if(description["x_cx_native"]["moduleMetadataDeclared"].get<bool>())
                description["x_cx_native"]["interface"]="installed-headers-artifact-and-explicit-module-metadata";
            auto exported=export_package(description);
            if(!exported) return std::unexpected(exported.error());
            result["files"][descriptor]=std::move(*exported);
            result["packages"].push_back({{"name",name},{"manifest",entry["manifest"]},{"descriptor",descriptor},{"configurations",config_names},
                {"nativeTarget",entry.value("nativeTarget",Json{})},{"scope",entry.value("scope",Json{})}});
            if(manifest["native"].value("modules",false)) result["limitations"].push_back({{"package",name},{"code","module-bmi-not-exported"},
                {"message","Module source descriptions and explicitly declared ABI metadata do not create an installed BMI; only separately supplied compatible material can be consumed"}});
            if(manifest.contains("target")) result["limitations"].push_back({{"package",name},{"code","build-overlays-not-executed"},
                {"message","Installed artifact selection is explicit; target source overlays and build commands are not executed by CPS export"}});
        }
        return result;
    } catch(const Json::exception& failure) {
        return std::unexpected(error(string("Malformed workspace installation: ")+failure.what()));
    }
}

Result<Json> export_workspace_installation(const Path& workspace_root,const Json& mapping) {
    auto options=settings(mapping);
    if(!options) return std::unexpected(options.error());
    const auto spelling=u8(workspace_root);
    if(spelling.empty() || spelling.starts_with("//") || spelling.starts_with("\\\\") || spelling.find('\0')!=string::npos)
        return std::unexpected(error("Workspace export requires an explicit local root"));
    std::error_code code;
    const auto root=fs::weakly_canonical(workspace_root,code);
    if(code) return std::unexpected(error("Workspace root is unavailable",workspace_root));
    Json manifests=Json::object();
    for(const auto& [name,entry]:mapping["packages"].items()) {
        if(!entry.is_object() || !entry.contains("manifest") || !text(entry["manifest"]) || !relative(entry["manifest"].get<string>()))
            return std::unexpected(error("Each selected manifest must have a relative local workspace path"));
        const auto file=fs::weakly_canonical(root/path(entry["manifest"].get<string>()),code);
        auto part=file.begin(); bool inside=!code;
        for(const auto& expected:root) { if(part==file.end() || *part!=expected) { inside=false; break; } ++part; }
        if(!inside) return std::unexpected(error("Selected manifest resolves outside the explicit workspace",file));
        std::ifstream input(file,std::ios::binary);
        if(!input) return std::unexpected(error("Cannot open explicitly selected native manifest",file));
        string content; std::array<char,8192> bytes;
        while(input) {
            input.read(bytes.data(),static_cast<std::streamsize>(bytes.size()));
            const auto count=static_cast<std::size_t>(input.gcount());
            if(count>Limits{}.max_bytes-content.size()) return std::unexpected(error("Selected manifest exceeds input byte limit",file));
            content.append(bytes.data(),count);
        }
        if(!input.eof()) return std::unexpected(error("Cannot finish reading selected native manifest",file));
        try { manifests[name]=parse_toml(content,u8(file)); }
        catch(const std::exception& failure) { return std::unexpected(error(failure.what(),file)); }
    }
    auto exported=export_workspace_installation(manifests,mapping);
    if(exported) (*exported)["workspaceRoot"]=u8(root);
    return exported;
}
} // namespace cx::cps
