// SPDX-License-Identifier: Apache-2.0
#include "msvc_backend.hpp"
#include "msvc_header_units.hpp"
#include "msvc_std_module.hpp"
#include "msvc_dependency_report.hpp"
#include "msvc_module_batch_apply.hpp"
#include "msvc_module_partitions.hpp"
#include <algorithm>
#include <cctype>
#include <map>
#include <set>

namespace cx::msvc {
namespace {
[[noreturn]] void module_fail(const string& code, const string& text) { fail(code, text); }
string text(const Json& object, const char* field, const string& context, bool optional = false) {
    if (optional && !object.contains(field)) return {};
    if (!object.contains(field) || !object.at(field).is_string()) module_fail("msvc_modules_invalid_project", context + " requires string " + field);
    const auto value = object.at(field).get<string>();
    if ((!optional && value.empty()) || value.find_first_of("\r\n") != string::npos || value.find('\0') != string::npos)
        module_fail("msvc_modules_invalid_project", context + " has invalid " + field);
    return value;
}
bool valid_name(const string& name) {
    if (name.empty()) return false;
    bool begin = true, partition = false;
    for (unsigned char ch : name) {
        if (ch == '.' || ch == ':') {
            if (begin || (ch == ':' && partition)) return false;
            partition = partition || ch == ':'; begin = true;
        } else {
            if (!(std::isalnum(ch) || ch == '_') || (begin && std::isdigit(ch))) return false;
            begin = false;
        }
    }
    return !begin;
}
string component(const string& value) {
    if (value.empty() || value == "." || value == ".." || !std::all_of(value.begin(), value.end(), [](unsigned char c) { return std::isalnum(c) || c == '_' || c == '-' || c == '.'; }))
        module_fail("msvc_modules_invalid_component", "invalid IFC identity component");
    return value;
}
struct Unit {
    string id, name, source, object, ifc;
    Json input, header_units = Json::array();
    Strings imports;
    bool exported = false, partition = false, provides = false, implementation = false;
};
string source_position(const Unit& unit, const string& imported) {
    const auto scan = unit.input.value("moduleScan", Json::object());
    for (const auto& origin : scan.value("imports", Json::array()))
        if (origin.value("resolved", string{}) == imported || origin.value("name", string{}) == imported)
            return unit.source + ": byte " + std::to_string(origin.at("offset").get<std::size_t>());
    if (scan.contains("declaration") && scan.at("declaration").is_object())
        return unit.source + ": byte " + std::to_string(scan.at("declaration").at("offset").get<std::size_t>());
    return unit.source;
}
}
Json module_actions(const Json& toolchain, const Json& project) {
    if (toolchain.value("format", string{}) != "cx-msvc-toolchain/1" || toolchain.value("family", string{}) != "msvc")
        module_fail("msvc_modules_invalid_toolchain", "module planning requires an MSVC toolchain");
    if (!project.is_object() || !project.contains("units") || !project.at("units").is_array())
        module_fail("msvc_modules_invalid_project", "module project requires a units array");
    const auto directory = fs::absolute(path(project.value("directory", string(".")))).lexically_normal();
    auto absolute = [&](const string& value) { const auto p = path(value); return u8((p.is_absolute() ? p : directory/p).lexically_normal()); };
    const string runtime = project.value("runtime", string("MD")), configuration = project.value("configuration", string("dev"));
    if (runtime != "MD" && runtime != "MDd" && runtime != "MT" && runtime != "MTd") module_fail("msvc_modules_invalid_runtime", "invalid module runtime");
    const auto output_root = path(absolute(project.value("outputDirectory", string(".cx/msvc/modules"))));
    const auto standard = project.value("standard", Json(20));
    const auto language_identity = standard == Json("latest") ? string("latest") :
        standard.is_number_integer() ? "cxx" + std::to_string(standard.get<int>()) : string("invalid");
    const auto ifc_root = output_root / path(component(toolchain.at("toolsetVersion").get<string>())) /
        path(component(toolchain.at("sdkVersion").get<string>())) / path(component(toolchain.at("target").get<string>())) /
        path(runtime) / path(component(configuration)) / path(component(language_identity)) / "ifc";
    const bool syntax_only = project.value("syntaxOnly", false);
    Json expected{{"family", "msvc"}, {"target", toolchain.at("target")}, {"toolsetVersion", toolchain.at("toolsetVersion")},
                  {"sdkVersion", toolchain.at("sdkVersion")}, {"runtime", runtime}, {"configuration", configuration},
                  {"standard", standard}};
    Json declarations = project.at("units");
    Json batch_report = nullptr;
    if (project.contains("batchDependencyReport")) {
        auto report = project.at("batchDependencyReport");
        string report_path;
        if (report.is_string()) {
            report_path = absolute(report.get<string>());
            const auto filename = path(report_path);
            std::error_code ec;
            const auto size = fs::file_size(filename, ec);
            if (ec || size > 16u*1024u*1024u) module_fail("msvc_modules_dependency_report", "batch dependency report must be readable and at most 16 MiB: " + report_path);
            try { report = Json::parse(read(filename)); }
            catch (const std::exception& error) { module_fail("msvc_modules_dependency_report", "cannot read batch dependency report: " + string(error.what())); }
        }
        batch_report = module_batch_apply(declarations, report, directory);
        if (batch_report.at("status") != "ready")
            module_fail("msvc_modules_dependency_report", batch_report.at("diagnostics").dump());
        declarations = Json::array();
        for (const auto& row : batch_report.at("units")) {
            auto unit = row.at("unit");
            if (unit.contains("dependencyReport")) module_fail("msvc_modules_dependency_report", "a unit cannot supply both individual and batch dependency reports");
            unit = apply_module_dependency_record(unit, unit.at("dependencyFacts"), unit.at("dependencyReportSchema"), directory);
            if (!report_path.empty()) unit["dependencyReportInput"] = report_path;
            declarations.push_back(std::move(unit));
        }
    }
    Json header_plan{{"actions", Json::array()}, {"exports", Json::array()}};
    if (project.contains("headerUnits"))
        header_plan = header_unit_plan(toolchain, {{"directory", u8(directory)}, {"outputDirectory", u8(output_root)},
            {"runtime", runtime}, {"configuration", configuration}, {"standard", standard},
            {"units", project.at("headerUnits")}, {"unitTemplate", project.value("unitTemplate", Json::object())}, {"syntaxOnly", syntax_only}});
    if (project.contains("standardLibrary")) {
        auto request = project.at("standardLibrary");
        if (!request.is_object()) module_fail("msvc_std_module", "standardLibrary must be an explicit source object");
        if (request.contains("standard") && request.at("standard") != standard)
            module_fail("msvc_modules_standard", "standard library and consumers differ in language mode");
        request["directory"] = u8(directory); request["outputDirectory"] = u8(output_root);
        request["runtime"] = runtime; request["configuration"] = configuration; request["standard"] = standard;
        request["unitTemplate"] = project.value("unitTemplate", Json::object());
        const auto library = std_module_plan(toolchain, request);
        for (const auto& unit : library.at("units")) declarations.push_back(unit);
    }
    std::map<string, Unit> units;
    std::map<string, string> providers, external;
    std::map<string, Strings> external_imports;
    std::map<string, Json> external_materials;
    std::set<string> filenames;
    std::size_t ordinal = 0;
    for (auto entry : declarations) {
        if (entry.contains("dependencyReport")) {
            auto report = entry.at("dependencyReport");
            if (report.is_string()) {
                const auto filename = path(absolute(report.get<string>()));
                std::error_code ec;
                const auto size = fs::file_size(filename, ec);
                if (ec || size > 16u*1024u*1024u) module_fail("msvc_modules_dependency_report", "explicit dependency report must be readable and at most 16 MiB: " + u8(filename));
                try { report = Json::parse(read(filename)); }
                catch (const std::exception& error) { module_fail("msvc_modules_dependency_report", "cannot read explicit dependency report: " + string(error.what())); }
                entry["dependencyReportInput"] = u8(filename);
            }
            entry = apply_module_dependency_report(entry, report, directory);
        }
        Unit unit; unit.input = entry;
        unit.name = text(entry, "name", "module unit", true);
        unit.id = entry.value("id", unit.name.empty() ? "consumer-" + std::to_string(ordinal) : unit.name);
        ++ordinal;
        if (unit.id.empty() || unit.id.find_first_of("\r\n") != string::npos) module_fail("msvc_modules_invalid_name", "invalid module unit id");
        if (!unit.name.empty() && !valid_name(unit.name)) module_fail("msvc_modules_invalid_name", "invalid module name: " + unit.name);
        unit.source = absolute(text(entry, "source", unit.id)); unit.object = absolute(text(entry, "object", unit.id));
        unit.exported = entry.value("interface", false);
        unit.partition = unit.name.find(':') != string::npos;
        unit.provides = unit.exported || unit.partition;
        unit.implementation = entry.value("implementation", entry.value("moduleDeclaration", false));
        if (unit.exported && unit.name.empty()) module_fail("msvc_modules_invalid_name", "an interface requires a module name");
        if (entry.contains("runtime") && entry.at("runtime") != runtime) module_fail("msvc_modules_invalid_runtime", "module unit runtime differs from IFC identity");
        if (entry.contains("configuration") && entry.at("configuration") != configuration) module_fail("msvc_modules_invalid_project", "module unit configuration differs from IFC identity");
        unit.input["runtime"] = runtime; unit.input["configuration"] = configuration;
        if (!entry.contains("imports") || !entry.at("imports").is_array()) module_fail("msvc_modules_invalid_import", "module unit requires an imports array: " + unit.id);
        for (const auto& value : entry.at("imports")) {
            if (!value.is_string()) module_fail("msvc_modules_invalid_import", "import must name a module");
            string name = value.get<string>();
            if (name.starts_with(':')) {
                if (unit.name.empty()) module_fail("msvc_modules_invalid_import", "a relative partition import requires an owning module");
                name = unit.name.substr(0, unit.name.find(':')) + name;
            }
            if (!valid_name(name)) module_fail("msvc_modules_invalid_import", "invalid module import: " + name);
            unit.imports.push_back(name);
        }
        // An ordinary implementation implicitly imports its primary interface;
        // implementation partitions do not, avoiding a false primary/partition cycle.
        unit.header_units = entry.value("headerUnits", Json::array());
        if (!unit.header_units.is_array()) module_fail("msvc_modules_invalid_header_unit", "headerUnits must be an array");
        for (const auto& material : unit.header_units) {
            if (!material.is_object() || !material.contains("abi")) module_fail("msvc_modules_header_abi", "header-unit references require an explicit ABI identity");
            for (const auto& [field,value] : expected.items())
                if (!material.at("abi").contains(field) || material.at("abi").at(field) != value)
                    module_fail("msvc_modules_header_abi", "header-unit reference differs in " + field + ": " + unit.id);
        }
        if (unit.provides) {
            string filename = unit.name; std::replace(filename.begin(), filename.end(), ':', '+'); filename += ".ifc";
            string folded = filename; std::transform(folded.begin(), folded.end(), folded.begin(), [](unsigned char c) { return char(std::tolower(c)); });
            if (!filenames.insert(folded).second) module_fail("msvc_modules_ifc_collision", "module names collide in IFC output paths");
            unit.ifc = entry.contains("ifc") ? absolute(text(entry, "ifc", unit.id)) : u8(ifc_root/path(filename));
            auto output_key = unit.ifc;
            std::transform(output_key.begin(), output_key.end(), output_key.begin(), [](unsigned char c) { return char(std::tolower(c)); });
            if (!filenames.insert(output_key).second) module_fail("msvc_modules_ifc_collision", "module providers claim the same IFC output");
            if (!providers.emplace(unit.name, unit.id).second) module_fail("msvc_modules_duplicate_name", "duplicate module provider: " + unit.name);
        }
        if (!units.emplace(unit.id, std::move(unit)).second) module_fail("msvc_modules_duplicate_name", "duplicate module unit id");
    }
    for (const auto& item : project.value("externalModules", Json::array())) {
        const auto name = text(item, "name", "external module"), file = absolute(text(item, "ifc", "external module"));
        if (!valid_name(name) || path(file).extension() != ".ifc") module_fail("msvc_modules_invalid_import", "external modules require a named .ifc material");
        const auto abi = item.value("abi", Json::object());
        for (const auto& [field, value] : expected.items())
            if (!abi.contains(field) || abi.at(field) != value) module_fail("msvc_modules_external_abi", "external IFC differs in " + field + ": " + name);
        if (providers.contains(name) || !external.emplace(name, file).second) module_fail("msvc_modules_duplicate_name", "duplicate external module provider: " + name);
        const auto imports = item.value("imports", Json::array());
        if (!imports.is_array()) module_fail("msvc_modules_invalid_import", "external IFC imports must be an array: " + name);
        std::set<string> seen_imports;
        for (const auto& value : imports) {
            if (!value.is_string()) module_fail("msvc_modules_invalid_import", "external IFC import must name a module: " + name);
            auto imported = value.get<string>();
            if (imported.starts_with(':')) imported = name.substr(0, name.find(':')) + imported;
            if (!valid_name(imported)) module_fail("msvc_modules_invalid_import", "invalid external IFC import: " + imported);
            if (imported.find(':') != string::npos && imported.substr(0, imported.find(':')) != name.substr(0, name.find(':')))
                module_fail("msvc_modules_invalid_import", "an external partition may be imported only by its owning module: " + imported);
            if (!seen_imports.insert(imported).second) module_fail("msvc_modules_duplicate_import", "duplicate external IFC import in " + name + ": " + imported);
            external_imports[name].push_back(imported);
        }
        auto material = item;
        material["name"] = name; material["ifc"] = file;
        material["imports"] = external_imports[name];
        external_materials.emplace(name, std::move(material));
    }
    if (external.contains("std.compat") && external.contains("std") &&
        std::find(external_imports["std.compat"].begin(), external_imports["std.compat"].end(), "std") == external_imports["std.compat"].end()) {
        external_imports["std.compat"].push_back("std");
        external_materials["std.compat"]["imports"] = external_imports["std.compat"];
    }
    Json edges = Json::array();
    std::map<string, unsigned char> external_state;
    Strings external_order, external_path;
    auto external_origin = [&](const string& name) {
        const auto& material = external_materials.at(name);
        return material.contains("metadataSource") ? text(material, "metadataSource", "external IFC metadata") : external.at(name);
    };
    auto visit_external = [&](auto&& self, const string& name) -> void {
        if (external_state[name] == 2) return;
        if (external_state[name] == 1)
            module_fail("msvc_modules_external_cycle", external_origin(name) + ": installed IFC import cycle: " + join(external_path, " -> ") + " -> " + name);
        if (external_path.size() >= 64)
            module_fail("msvc_modules_external_depth", external_origin(name) + ": installed IFC import depth exceeds 64");
        external_state[name] = 1; external_path.push_back(name);
        for (const auto& imported : external_imports.at(name)) {
            if (!external.contains(imported))
                module_fail("msvc_modules_missing_external_import", external_origin(name) + ": installed IFC " + name +
                    " requires an explicitly selected installed provider for " + imported);
            self(self, imported);
            edges.push_back({{"from", imported}, {"to", name}, {"kind", "external-ifc-import"}});
        }
        external_path.pop_back(); external_state[name] = 2; external_order.push_back(name);
    };
    for (const auto& [name, _] : external) visit_external(visit_external, name);
    for (auto& [_, unit] : units)
        if (!unit.name.empty() && !unit.exported && !unit.partition &&
            (unit.implementation || providers.contains(unit.name) || external.contains(unit.name)) &&
            std::find(unit.imports.begin(), unit.imports.end(), unit.name) == unit.imports.end()) unit.imports.push_back(unit.name);
    std::map<string, unsigned char> state;
    Strings order;
    auto visit = [&](auto&& self, const string& id) -> void {
        if (state[id] == 2) return;
        if (state[id] == 1) module_fail("msvc_modules_cycle", "module import cycle includes " + id);
        state[id] = 1;
        auto& unit = units.at(id);
        std::set<string> seen;
        for (const auto& imported : unit.imports) {
            if (imported.find(':') != string::npos && (unit.name.empty() ||
                imported.substr(0, imported.find(':')) != unit.name.substr(0, unit.name.find(':'))))
                module_fail("msvc_modules_invalid_import", "a partition may be imported only by its owning module: " + imported);
            if (!seen.insert(imported).second) module_fail("msvc_modules_duplicate_import", "duplicate import in " + id + ": " + imported);
            if (providers.contains(imported)) { self(self, providers.at(imported)); edges.push_back({{"from", providers.at(imported)}, {"to", id}, {"name", imported}, {"kind", "module"}}); }
            else if (external.contains(imported)) edges.push_back({{"from", imported}, {"to", id}, {"kind", "external-ifc"}});
            else {
                bool header = false;
                for (const auto& material : unit.header_units) if (material.value("name", string{}) == imported) header = true;
                if (!header) module_fail("msvc_modules_missing_import", source_position(unit, imported) + ": unprovided module or standard module " + imported);
            }
            if (imported == "std.compat" && providers.contains("std")) {
                self(self, providers.at("std"));
                edges.push_back({{"from", providers.at("std")}, {"to", id}, {"name", "std"}, {"kind", "module"}});
            }
        }
        state[id] = 2; order.push_back(id);
    };
    // The normalized local partition planner supplies the provider sequence
    // for a wholly local named-module graph. Existing traversal still owns
    // external/header-unit closure and the final real action/IFC paths.
    bool local_partition_graph=external.empty();
    Json partition_declarations=Json::array();
    Strings partition_ids;
    for(const auto& [id,unit]:units) if(unit.provides) {
        if(!unit.header_units.empty()) local_partition_graph=false;
        const auto separator=unit.name.find(':');
        Json declaration{{"source",unit.source},{"module",unit.name.substr(0,separator)},
            {"partition",separator==string::npos?Json(nullptr):Json(unit.name.substr(separator+1))},
            {"interface",unit.exported},{"imports",Json::array()}};
        for(const auto& imported:unit.imports) {
            if(!providers.contains(imported)) local_partition_graph=false;
            declaration["imports"].push_back({{"resolved",imported}});
        }
        partition_declarations.push_back(std::move(declaration)); partition_ids.push_back(id);
    }
    if(local_partition_graph && !partition_declarations.empty()) {
        const auto planned=module_partition_plan(partition_declarations,configuration);
        if(!planned.at("diagnostics").empty()) {
            const auto& issue=planned.at("diagnostics").front();
            module_fail("msvc_modules_partition",issue.value("message",string("local partition dependency cannot be expressed")));
        }
        for(const auto& provider:planned.at("units"))
            visit(visit,partition_ids.at(provider.at("moduleIndex").get<std::size_t>()));
    }
    for (const auto& [id, _] : units) visit(visit, id);
    Json actions = header_plan.at("actions"), records = Json::array(), exports = Json::array();
    std::set<string> exported_external;
    for (const auto& material : header_plan.at("exports")) {
        for (const auto& imported : material.at("imports"))
            edges.push_back({{"from", "@header:" + imported.get<string>()}, {"to", "@header:" + material.at("name").get<string>()}, {"kind", "header-unit"}});
        records.push_back({{"id", "@header:" + material.at("name").get<string>()}, {"kind", "header-unit"},
            {"source", material.at("path")}, {"object", material.at("object")}, {"ifc", material.at("ifc")}});
    }
    for (const auto& id : order) {
        const auto& unit = units.at(id);
        auto request = unit.input;
        request["source"] = unit.source; request["object"] = unit.object; request["directory"] = u8(directory);
        if (!request.contains("standard")) request["standard"] = project.value("standard", Json(20));
        if (request.at("standard") != expected.at("standard")) module_fail("msvc_modules_standard", "module unit differs from the project IFC language mode");
        if (request.at("standard").is_number_integer() && request.at("standard").get<int>() < 20) module_fail("msvc_modules_standard", "named modules require C++20 or newer");
        request["syntaxOnly"] = syntax_only && !unit.provides;
        Json module{{"interface", unit.provides}, {"internalPartition", unit.partition && !unit.exported},
                    {"references", Json::object()}, {"headerUnits", unit.header_units}};
        if (unit.provides) module["ifc"] = unit.ifc;
        Strings reference_order;
        std::set<string> referenced;
        auto reference = [&](auto&& self, const string& name) -> void {
            if (!referenced.insert(name).second) return;
            if (name == "std.compat") {
                if (!providers.contains("std") && !external.contains("std"))
                    module_fail("msvc_modules_missing_import", source_position(unit, name) + ": std.compat requires its std IFC provider");
                self(self, "std");
            }
            if (providers.contains(name)) {
                for (const auto& imported : units.at(providers.at(name)).imports) self(self, imported);
                module["references"][name] = units.at(providers.at(name)).ifc;
            } else if (external.contains(name)) {
                for (const auto& imported : external_imports.at(name)) self(self, imported);
                module["references"][name] = external.at(name);
                if (unit.provides) exported_external.insert(name);
            } else return; // Existing explicitly bound header units use headerUnits.
            reference_order.push_back(name);
        };
        for (const auto& imported : unit.imports) reference(reference, imported);
        module["referenceOrder"] = reference_order;
        Json metadata_inputs = request.value("cpsModuleMetadata", Json::array());
        for (const auto& name : reference_order)
            if (external_materials.contains(name) && external_materials.at(name).contains("metadataSource")) {
                const auto source = text(external_materials.at(name), "metadataSource", "external IFC metadata");
                if (std::find(metadata_inputs.begin(), metadata_inputs.end(), Json(source)) == metadata_inputs.end()) metadata_inputs.push_back(source);
            }
        if (!metadata_inputs.empty()) request["cpsModuleMetadata"] = std::move(metadata_inputs);
        for (const auto& material : unit.header_units)
            edges.push_back({{"from", "@header:" + material.value("name", string{})}, {"to", id}, {"kind", "header-unit"}});
        if (unit.input.contains("dependencyFacts")) {
            for (const auto& imported : unit.input.at("dependencyFacts").at("requires")) {
                if (imported.at("bmi").is_null()) continue;
                const auto name = imported.at("name").get<string>();
                const auto& references = module.at("references");
                if (!references.contains(name) || absolute(references.at(name).get<string>()) != imported.at("bmi").get<string>())
                    module_fail("msvc_modules_dependency_conflict", "dependency report BMI differs from the selected ABI-bound module material: " + name);
            }
        }
        request["module"] = module;
        auto action = compile_action(toolchain, request);
        action["metadata"]["moduleUnitId"] = id; action["metadata"]["moduleName"] = unit.name;
        if(unit.provides) action["metadata"]["moduleDelivery"]={
            {"name",unit.name},{"ifc",unit.ifc},{"imports",unit.imports},
            {"kind",unit.partition?"partition":"named"}};
        if (unit.input.contains("moduleScan")) action["metadata"]["moduleScan"] = unit.input.at("moduleScan");
        action["metadata"]["modulePrerequisite"] = syntax_only && unit.provides;
        if (unit.input.value("standardLibraryModule", false)) action["metadata"]["standardLibraryModule"] = unit.name;
        actions.push_back(std::move(action));
        records.push_back({{"id", id}, {"name", unit.name}, {"source", unit.source}, {"object", unit.object},
            {"ifc", unit.ifc}, {"interface", unit.exported}, {"partition", unit.partition}, {"providesIFC", unit.provides}, {"imports", unit.imports}});
        if (unit.provides) exports.push_back({{"name", unit.name}, {"ifc", unit.ifc}, {"abi", expected}, {"imports", unit.imports}});
    }
    Json complete_exports = Json::array(), external_records = Json::array();
    for (const auto& name : external_order) {
        external_records.push_back(external_materials.at(name));
        if (exported_external.contains(name)) complete_exports.push_back(external_materials.at(name));
    }
    for (const auto& material : exports) complete_exports.push_back(material);
    Json result{{"format", "cx-msvc-modules/1"}, {"actions", actions}, {"units", records}, {"edges", edges}, {"exports", complete_exports},
            {"externalOrder", external_order}, {"externalModules", external_records},
            {"syntaxOnly", syntax_only}, {"modulePrerequisitesProduceIFC", syntax_only && !providers.empty()}};
    if (!batch_report.is_null()) result["batchDependencyReport"] = std::move(batch_report);
    return result;
}
} // namespace cx::msvc
