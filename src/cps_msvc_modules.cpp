// SPDX-License-Identifier: Apache-2.0
#include "cps_msvc_modules.hpp"
#include "cps_modules.hpp"
#include "cps_native_module_requirements.hpp"
#include "cps_native_abi_selection.hpp"
#include <algorithm>
#include <array>
#include <cctype>
#include <fstream>
#include <functional>
#include <map>
#include <set>

namespace cx {
namespace {
[[noreturn]] void module_error(const string& code, const string& message, const Path& source = {}) {
    internal::Failure error("cps", message);
    error.evidence = {{"provider", "cps"}, {"code", code}, {"source", u8(source)}};
    throw error;
}
string text(const Json& value, const char* field, const Path& source) {
    if (!value.is_object() || !value.contains(field) || !value.at(field).is_string())
        module_error("module-metadata-field", string("installed module metadata requires ") + field, source);
    const auto result = value.at(field).get<string>();
    if (result.empty() || result.find_first_of("\r\n") != string::npos || result.find('\0') != string::npos)
        module_error("module-metadata-field", string("installed module metadata has invalid ") + field, source);
    return result;
}
Json metadata(const Path& file) {
    std::ifstream input(file, std::ios::binary);
    if (!input) module_error("missing-module-metadata", "cannot open the explicit CPS module metadata", file);
    string content;
    std::array<char, 8192> buffer{};
    constexpr std::size_t maximum = 16 * 1024 * 1024;
    while (input) {
        input.read(buffer.data(), static_cast<std::streamsize>(buffer.size()));
        const auto count = static_cast<std::size_t>(input.gcount());
        if (count > maximum - content.size()) module_error("module-metadata-limit", "CPS module metadata exceeds 16 MiB", file);
        content.append(buffer.data(), count);
    }
    if (!input.eof()) module_error("module-metadata-read", "cannot read the explicit CPS module metadata", file);
    try { return Json::parse(content); }
    catch (const Json::exception&) { module_error("module-metadata-json", "CPS module metadata is not a JSON document", file); }
}
bool module_name(const string& name) {
    bool start=true,partition=false;
    if(name.empty()) return false;
    for(const unsigned char character:name) {
        if(character=='.' || character==':') {
            if(start || (character==':' && partition)) return false;
            partition=partition || character==':'; start=true;
        } else {
            if(!(std::isalnum(character) || character=='_') ||
               (start && std::isdigit(character))) return false;
            start=false;
        }
    }
    return !start;
}
}
void cps_msvc_native_identity(const Plan& plan,const Node& owner,const Json& expected,bool tests) {
    std::set<string> seen;
    std::function<void(const Node&)> visit=[&](const Node& node) {
        if(!seen.insert(node.id).second) return;
        if(installed_cps(node)) for(const auto& selected:node.cfg.at("installedCps").at("selected")) {
            if(!selected.value("link",true)) continue;
            const auto attrs=selected.value("attributes",Json::object());
            const auto kind=attrs.value("type",string{});
            if((kind=="archive" || kind=="dylib") && attrs.contains("x_cx_native_target") &&
               attrs.at("x_cx_native_target")!=plan.target.id)
                module_error("native-target","installed native library differs from the actual MSVC target",path(selected.value("descriptor",string{})));
            if((kind!="archive" && kind!="dylib") || !attrs.contains("x_cx_native_abi")) continue;
            const auto source=path(selected.value("descriptor",string{}));
            const auto& identity=attrs.at("x_cx_native_abi");
            if(!identity.is_object()) module_error("native-abi","installed native ABI must be an object",source);
            const auto role=identity.value("role",kind=="archive"?string("static"):string("shared"));
            const auto canonical=[&](const Json& abi) {
                return Json{{"architecture",abi.value("target",string{})},{"abi",abi.value("family",string{})},
                    {"crt",abi.value("runtime",string{})},{"configuration",abi.value("configuration",string{})},
                    {"toolset",abi.value("toolsetVersion",string{})},{"role",role}};
            };
            auto component=attrs; component["x_cx_native_abi"]=canonical(identity);
            const auto selected_abi=cps::select_native_abi({component},canonical(expected));
            if(selected_abi.status!=cps::NativeAbiStatus::compatible) {
                string reason="Installed native ABI has no compatible MSVC selection";
                if(!selected_abi.candidates.empty()) for(const auto& detail:selected_abi.candidates.front().reasons) reason+="; "+detail;
                module_error("native-abi",reason,source);
            }
            for(const auto* field:{"family","target","toolsetVersion","sdkVersion","runtime","configuration"})
                if(!expected.contains(field) || !identity.contains(field) || identity.at(field)!=expected.at(field))
                    module_error("native-abi","installed native library differs from the MSVC consumer in "+string(field),source);
        }
        for(const auto& dependency:node.deps)
            if(node.id==owner.id || std::ranges::find(node.private_deps,dependency)==node.private_deps.end())
                visit(plan.nodes.at(dependency));
    };
    visit(owner);
    if(tests) for(const auto& dependency:owner.dev_deps) visit(plan.nodes.at(dependency));
}
Json cps_msvc_module_materials(const Plan& plan, const Node& owner, const Json& toolchain,
                               const Json& expected, bool tests) {
    Json result{{"externalModules", Json::array()}, {"metadataFiles", Json::array()}, {"materials", Json::array()}};
    std::set<string> seen, metadata_files;
    std::map<string, Json> providers;
    std::function<void(const Node&)> walk = [&](const Node& node) {
        if (!seen.insert(node.id).second) return;
        if (installed_cps(node)) {
            const auto& installed = node.cfg.at("installedCps");
            for (const auto& item : installed.at("selected")) {
                if (!item.value("compile", true)) continue;
                const auto attrs = item.value("attributes", Json::object());
                if (!attrs.contains("cpp_module_metadata")) continue;
                if (toolchain.value("family", string{}) != "msvc" || plan.target.abi != "msvc")
                    module_error("module-backend", "installed IFC consumption requires the actual MSVC toolchain and target");
                const auto descriptor = path(text(item, "descriptor", node.dir));
                const auto component = text(item, "component", descriptor);
                const auto configuration = text(item, "configuration", descriptor);
                const Json* material = nullptr;
                for (const auto& entry : installed.at("material").at("selected"))
                    if (entry.value("descriptor", string{}) == u8(descriptor) && entry.value("component", string{}) == component &&
                        entry.value("configuration", string{}) == configuration && entry.value("version", string{}) == item.value("version", string{})) {
                        material = &entry; break;
                    }
                if (!material) module_error("module-coordinate", "selected CPS module has no matching descriptor/component/configuration material", descriptor);
                cps::Package package;
                package.descriptor = descriptor; package.prefix = path(text(*material, "prefix", descriptor));
                package.name = text(item, "package", descriptor); package.version = item.value("version", string{});
                cps::modules::Identity caller{plan.target.id, "msvc", text(toolchain, "toolsetVersion", descriptor),
                    text(expected, "runtime", descriptor), configuration};
                auto request = cps::modules::request(package, {component, configuration, attrs}, caller);
                if (!request) module_error(request.error().code, request.error().message, request.error().source);
                if (!*request) continue;
                const auto file = (**request).metadata_path;
                const auto document = metadata(file);
                if (!document.is_object() || !document.contains("format") || !document.at("format").is_string() ||
                    document.at("format") != "cx-cps-msvc-modules/1" ||
                    !document.contains("modules") || !document.at("modules").is_array() || document.at("modules").empty())
                    module_error("module-metadata-format", "expected cx-cps-msvc-modules/1 with a nonempty modules array", file);
                if (document.at("modules").size() > 4096 || result.at("externalModules").size() + document.at("modules").size() > 4096)
                    module_error("module-metadata-limit", "installed module closure exceeds 4096 declarations", file);
                if (metadata_files.insert(u8(file)).second) result["metadataFiles"].push_back(u8(file));
                if(attrs.contains("file_sets")) {
                    auto expanded_sets=cps::expand_file_sets(package,attrs);
                    if(!expanded_sets) module_error(expanded_sets.error().code,expanded_sets.error().message,expanded_sets.error().source);
                    std::vector<cps::native_modules::DeclaredFile> files;
                    for(const auto& declared:document.at("modules")) {
                        auto selected=cps::expand_path(package,text(declared,"ifc",file));
                        if(!selected) module_error(selected.error().code,selected.error().message,selected.error().source);
                        files.push_back({cps::native_modules::FileKind::prebuilt_bmi,*selected});
                    }
                    auto selected=cps::native_modules::select(package,{component,configuration,attrs},caller,*expanded_sets,files,string("msvc-ifc"));
                    if(!selected) module_error(selected.error().code,selected.error().message,selected.error().source);
                    if(!*selected || (**selected).status!=cps::native_modules::Status::supported)
                        module_error("module-abi","the selected CPS module file sets have no supported MSVC IFC profile",file);
                    // The explicit metadata format classifies these inputs as
                    // prebuilt IFCs. Do not infer module sources from suffixes.
                    if((**selected).compiler_inputs.size()!=document.at("modules").size())
                        module_error("module-files","the selected file sets do not provide every declared IFC",file);
                }
                for (const auto& module : document.at("modules")) {
                    const auto name = text(module, "name", file);
                    if (!module_name(name))
                        module_error("module-name", "installed module must declare a named module or partition", file);
                    if (module.contains("kind") && module.at("kind") != "named" && module.at("kind") != "partition")
                        module_error("module-kind", "CPS header-unit and non-named module materials are not connected to this adapter", file);
                    if(module.value("kind",string{})=="partition" && name.find(':')==string::npos)
                        module_error("module-kind","a partition material must name its owning module and partition",file);
                    if (!module.contains("imports") || !module.at("imports").is_array())
                        module_error("module-imports", "installed module must explicitly declare its imports array", file);
                    Strings imports;
                    std::set<string> imported_names;
                    for (const auto& value : module.at("imports")) {
                        if (!value.is_string() || value.get_ref<const string&>().empty())
                            module_error("module-imports", "installed module imports must name explicit modules", file);
                        auto imported = value.get<string>();
                        if(imported.starts_with(':')) imported=name.substr(0,name.find(':'))+imported;
                        if(!module_name(imported) || (imported.find(':')!=string::npos &&
                           imported.substr(0,imported.find(':'))!=name.substr(0,name.find(':'))))
                            module_error("module-imports", "installed partition imports require the same owning primary module", file);
                        if (!imported_names.insert(imported).second)
                            module_error("module-imports", "duplicate installed module import: " + imported, file);
                        imports.push_back(imported);
                    }
                    if (!module.contains("abi") || !module.at("abi").is_object())
                        module_error("module-abi", "installed IFC requires an explicit backend ABI object", file);
                    for (const auto& [field, value] : expected.items())
                        if (!module.at("abi").contains(field) || module.at("abi").at(field) != value)
                            module_error("module-abi", "installed IFC differs from the consumer in " + field + ": " + name, file);
                    auto expanded = cps::expand_path(package, text(module, "ifc", file));
                    if (!expanded) module_error(expanded.error().code, expanded.error().message, expanded.error().source);
                    if (expanded->extension() != ".ifc") module_error("module-format", "MSVC module material must name an explicit .ifc file", *expanded);
                    if (!fs::is_regular_file(*expanded)) module_error("missing-ifc", "the declared installed IFC material is absent", *expanded);
                    Json identity{{"package", package.name}, {"version", package.version},
                                  {"descriptor", u8(descriptor)}, {"component", component}, {"configuration", configuration},
                                  {"metadata", u8(file)}};
                    Json provider{{"name", name}, {"ifc", u8(*expanded)}, {"abi", module.at("abi")},
                                  {"imports", imports}, {"metadataSource", u8(file)}, {"cps", identity}};
                    identity["provider"] = provider;
                    if (providers.contains(name)) {
                        if (providers.at(name) == identity) continue;
                        module_error("module-provider-conflict", "multiple installed CPS components provide module " + name, file);
                    }
                    providers.emplace(name, identity);
                    result["externalModules"].push_back(provider);
                    result["materials"].push_back(identity);
                }
            }
        }
        for (const auto& id : node.deps)
            if (node.id == owner.id || std::ranges::find(node.private_deps, id) == node.private_deps.end()) walk(plan.nodes.at(id));
    };
    walk(owner);
    if (tests) for (const auto& id : owner.dev_deps) walk(plan.nodes.at(id));
    return result;
}
} // namespace cx
