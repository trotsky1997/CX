// SPDX-License-Identifier: Apache-2.0
#include "msvc_dependency_report.hpp"

#include <set>
#include <utility>

namespace cx::msvc {
namespace {

[[noreturn]] void report_error(const string& code, const string& location,
                               const string& message) {
    fail("msvc_dependency_report_" + code, location + ": " + message);
}

string report_string(const Json& value, const string& location) {
    if (!value.is_string()) report_error("type", location, "expected a string");
    const auto result = value.get<string>();
    if (result.empty() || result.find('\0') != string::npos ||
        result.find_first_of("\r\n") != string::npos)
        report_error("value", location, "expected a nonempty single-line string");
    return result;
}

Json report_path(const Json& value, const Path& directory, const string& location) {
    const auto spelling = report_string(value, location);
    try {
        const auto input = path(spelling);
        return u8((input.is_absolute() ? input : directory / input).lexically_normal());
    } catch (const std::exception& e) {
        report_error("path", location, e.what());
    }
}

Json optional_path(const Json& object, const char* field, const Path& directory,
                   const string& location) {
    if (!object.contains(field)) return nullptr;
    return report_path(object.at(field), directory, location + "." + field);
}

Json optional_string(const Json& object, const char* field, const string& location) {
    if (!object.contains(field)) return nullptr;
    return report_string(object.at(field), location + "." + field);
}

Json optional_bool(const Json& object, const char* field, const string& location) {
    if (!object.contains(field)) return nullptr;
    if (!object.at(field).is_boolean())
        report_error("type", location + "." + field, "expected a boolean");
    return object.at(field);
}

Json array_field(const Json& object, const char* field, const string& location) {
    if (!object.contains(field)) return Json::array();
    if (!object.at(field).is_array())
        report_error("type", location + "." + field, "expected an array");
    return object.at(field);
}

Json remaining_fields(const Json& object, const std::set<string>& known) {
    Json result = Json::object();
    for (auto it = object.begin(); it != object.end(); ++it)
        if (!known.contains(it.key())) result[it.key()] = it.value();
    return result;
}

// Preserve distinct entries when the same name refers to different material.
// Equality also preserves the first occurrence's position in the report.
void append_unique(Json& array, Json value) {
    for (const auto& existing : array)
        if (existing == value) return;
    array.push_back(std::move(value));
}

Json p1689_provider(const Json& item, const Path& directory, const string& location) {
    if (!item.is_object() || !item.contains("logical-name"))
        report_error("shape", location, "expected an object with logical-name");
    return Json{{"name", report_string(item.at("logical-name"), location + ".logical-name")},
                {"interface", optional_bool(item, "is-interface", location)},
                {"bmi", optional_path(item, "compiled-module-path", directory, location)},
                {"source", optional_path(item, "source-path", directory, location)}};
}

Json p1689_requirement(const Json& item, const Path& directory, const string& location,
                        bool& header) {
    if (!item.is_object() || !item.contains("logical-name"))
        report_error("shape", location, "expected an object with logical-name");
    const auto method = optional_string(item, "lookup-method", location);
    const auto unique = optional_bool(item, "unique-on-source-path", location);
    if (!method.is_null() && method != "by-name" && method != "include-angle" &&
        method != "include-quote")
        report_error("schema", location + ".lookup-method", "unsupported lookup method");
    header = method == "include-angle" || method == "include-quote" || unique == true;
    auto source = optional_path(item, "source-path", directory, location);
    if (unique == true && source.is_null())
        report_error("shape", location, "unique-on-source-path requires source-path");
    return Json{{"name", report_string(item.at("logical-name"), location + ".logical-name")},
                {"bmi", optional_path(item, "compiled-module-path", directory, location)},
                {"source", source}, {"lookupMethod", method}};
}

Json msvc_reference(const Json& item, bool header, const Path& directory,
                    const string& location) {
    const char* field = header ? "Header" : "Name";
    if (!item.is_object() || !item.contains(field))
        report_error("shape", location, string("expected an object with ") + field);
    const auto name = report_string(item.at(field), location + "." + field);
    Json source = nullptr;
    // Header is the producer's header spelling. Only an explicit Source field
    // establishes a physical source path for a header-unit reference.
    if (header) source = optional_path(item, "Source", directory, location);
    return Json{{"name", name}, {"bmi", optional_path(item, "BMI", directory, location)},
                {"source", source}, {"lookupMethod", nullptr}};
}

Json empty_record() {
    return Json{{"source", nullptr}, {"primaryOutput", nullptr},
                {"provides", Json::array()}, {"requires", Json::array()},
                {"includes", Json::array()}, {"headerUnits", Json::array()},
                {"extra", Json::object()}};
}

Json parse_msvc_record(const Json& data, const Path& directory, const string& location) {
    if (!data.is_object() || !data.contains("Source"))
        report_error("shape", location, "expected an object with Source");
    auto result = empty_record();
    result["source"] = report_path(data.at("Source"), directory, location + ".Source");
    result["primaryOutput"] = optional_path(data, "Output", directory, location);

    if (data.contains("ProvidedModule")) {
        const auto& provided = data.at("ProvidedModule");
        if (!provided.is_string())
            report_error("type", location + ".ProvidedModule", "expected a string");
        // MSVC uses an empty string when there is no provided module.
        if (!provided.get<string>().empty()) {
            const auto name = report_string(provided, location + ".ProvidedModule");
            result["provides"].push_back(Json{{"name", name}, {"interface", nullptr},
                {"bmi", nullptr}, {"source", result.at("source")}});
        }
    }

    const auto includes = array_field(data, "Includes", location);
    for (std::size_t i = 0; i < includes.size(); ++i) {
        const auto where = location + ".Includes[" + std::to_string(i) + "]";
        const auto& item = includes[i];
        if (item.is_object()) {
            if (!item.contains("Path")) report_error("shape", where, "missing Path");
            append_unique(result["includes"], report_path(item.at("Path"), directory, where + ".Path"));
        } else {
            append_unique(result["includes"], report_path(item, directory, where));
        }
    }
    for (const auto* field : {"ImportedModules", "ImportedHeaderUnits"}) {
        const bool header = string(field) == "ImportedHeaderUnits";
        const auto imports = array_field(data, field, location);
        for (std::size_t i = 0; i < imports.size(); ++i) {
            const auto where = location + "." + field + "[" + std::to_string(i) + "]";
            append_unique(result[header ? "headerUnits" : "requires"],
                          msvc_reference(imports[i], header, directory, where));
        }
    }
    result["extra"] = remaining_fields(data, {"Source", "Output", "ProvidedModule",
        "Includes", "ImportedModules", "ImportedHeaderUnits"});
    return result;
}

Json parse_p1689_rule(const Json& rule, const Path& directory, const Path& source_hint,
                      const string& location) {
    if (!rule.is_object()) report_error("type", location, "expected an object");
    if (!rule.contains("provides") && !rule.contains("requires") &&
        !rule.contains("primary-output") && !rule.contains("source-path"))
        report_error("schema", location, "unrecognized P1689 rule");
    auto result = empty_record();
    result["source"] = optional_path(rule, "source-path", directory, location);
    result["primaryOutput"] = optional_path(rule, "primary-output", directory, location);
    const auto provides = array_field(rule, "provides", location);
    for (std::size_t i = 0; i < provides.size(); ++i) {
        auto provider = p1689_provider(provides[i], directory,
            location + ".provides[" + std::to_string(i) + "]");
        if (result["source"].is_null() && !provider["source"].is_null())
            result["source"] = provider["source"];
        else if (!provider["source"].is_null() && result["source"] != provider["source"])
            report_error("shape", location, "providers disagree on source-path");
        append_unique(result["provides"], std::move(provider));
    }
    if (result["source"].is_null() && !source_hint.empty()) {
        const auto hint = u8(source_hint);
        result["source"] = report_path(Json(hint), directory, location + ".sourceHint");
    }
    const auto requires_items = array_field(rule, "requires", location);
    for (std::size_t i = 0; i < requires_items.size(); ++i) {
        bool header = false;
        auto requirement = p1689_requirement(requires_items[i], directory,
            location + ".requires[" + std::to_string(i) + "]", header);
        append_unique(result[header ? "headerUnits" : "requires"], std::move(requirement));
    }
    result["extra"] = remaining_fields(rule, {"source-path", "primary-output", "provides", "requires"});
    return result;
}

} // namespace

Json parse_dependency_report(const Json& document, const Path& directory,
                             const Path& source_hint) {
    if (!document.is_object()) report_error("schema", "document", "expected an object");
    Json result{{"format", "cx-msvc-dependency-report/1"},
                {"schema", ""}, {"records", Json::array()}, {"extra", Json::object()}};
    if (document.contains("Data") && !document.contains("rules")) {
        if (!document.contains("Version"))
            report_error("schema", "document", "MSVC Data requires Version");
        const auto& version = document.at("Version");
        if (!(version.is_string() || version.is_number_integer() || version.is_number_unsigned()))
            report_error("type", "Version", "expected a string or integer");
        result["schema"] = "msvc-data";
        const auto& data = document.at("Data");
        if (data.is_object()) {
            result["records"].push_back(parse_msvc_record(data, directory, "Data"));
        } else if (data.is_array() && !data.empty()) {
            for (std::size_t i = 0; i < data.size(); ++i)
                result["records"].push_back(parse_msvc_record(data[i], directory,
                    "Data[" + std::to_string(i) + "]"));
        } else {
            report_error("shape", "Data", "expected an object or nonempty array of objects");
        }
        result["extra"] = remaining_fields(document, {"Data"});
    } else if (document.contains("rules") && !document.contains("Data")) {
        if (!document.contains("version"))
            report_error("schema", "document", "P1689 rules require version");
        const auto& version = document.at("version");
        if (!(version.is_number_integer() || version.is_number_unsigned()))
            report_error("type", "version", "expected an integer");
        if (document.contains("revision") && !document.at("revision").is_number_integer())
            report_error("type", "revision", "expected an integer");
        const auto& rules = document.at("rules");
        if (!rules.is_array() || rules.empty())
            report_error("shape", "rules", "expected a nonempty array");
        result["schema"] = "p1689";
        for (std::size_t i = 0; i < rules.size(); ++i) {
            const Path hint = rules.size() == 1 ? source_hint : Path{};
            result["records"].push_back(parse_p1689_rule(rules[i], directory, hint,
                "rules[" + std::to_string(i) + "]"));
        }
        result["extra"] = remaining_fields(document, {"rules"});
    } else {
        report_error("schema", "document", "expected MSVC Version/Data or P1689 version/rules");
    }
    return result;
}
Json apply_module_dependency_report(const Json& unit, const Json& document, const Path& directory) {
    if (!unit.is_object() || !unit.contains("source") || !unit.at("source").is_string())
        report_error("unit", "unit", "an explicit module source is required");
    auto source = path(unit.at("source").get<string>());
    source = (source.is_absolute() ? source : directory / source).lexically_normal();
    const auto report = parse_dependency_report(document, directory, source);
    const Json* selected = nullptr;
    for (const auto& record : report.at("records")) {
        if (record.at("source").is_null() || path(record.at("source").get<string>()).lexically_normal() != source) continue;
        if (selected) report_error("unit", "records", "more than one dependency record matches the declared source");
        selected = &record;
    }
    if (!selected) report_error("unit", "records", "no dependency record matches the declared source");
    return apply_module_dependency_record(unit, *selected, report.at("schema"), directory);
}

Json apply_module_dependency_record(const Json& unit, const Json& record,
                                    const Json& schema, const Path& directory) {
    Json output = unit;
    auto imports = unit.value("imports", Json::array());
    if (!imports.is_array()) report_error("unit", "unit.imports", "expected an array");
    const auto& providers = record.at("provides");
    if (providers.size() > 1) report_error("unit", "provides", "one source unit cannot declare multiple named module providers");
    if (!providers.empty()) {
        const auto& provider = providers[0];
        if (unit.contains("name") && unit.at("name") != provider.at("name")) report_error("conflict", "unit.name", "differs from the explicit dependency provider");
        output["name"] = provider.at("name");
        if (!provider.at("interface").is_null()) {
            if (unit.contains("interface") && unit.at("interface") != provider.at("interface")) report_error("conflict", "unit.interface", "differs from the dependency report");
            output["interface"] = provider.at("interface");
        } else if (!unit.contains("interface")) report_error("unit", "unit.interface", "report does not state whether its provider is an interface; declare it explicitly");
        if (!provider.at("bmi").is_null()) {
            if (unit.contains("ifc")) {
                const auto existing = report_path(unit.at("ifc"), directory, "unit.ifc");
                if (existing != provider.at("bmi")) report_error("conflict", "unit.ifc", "differs from the dependency provider output");
            }
            output["ifc"] = provider.at("bmi");
        }
    }
    if (!record.at("primaryOutput").is_null() && unit.contains("object") &&
        report_path(unit.at("object"), directory, "unit.object") != record.at("primaryOutput"))
        report_error("conflict", "unit.object", "differs from the explicit dependency primary output");
    for (const auto& required : record.at("requires")) append_unique(imports, required.at("name"));
    output["imports"] = std::move(imports);
    for (const auto& header : record.at("headerUnits")) {
        bool matched = false;
        for (const auto& declared : unit.value("headerUnits", Json::array())) {
            if (!declared.is_object() || declared.value("name", string{}) != header.at("name").get<string>()) continue;
            if (!declared.contains("abi") || !declared.at("abi").is_object()) continue;
            if (!header.at("bmi").is_null() && (!declared.contains("ifc") || report_path(declared.at("ifc"), directory, "headerUnits.ifc") != header.at("bmi")))
                report_error("conflict", "headerUnits.ifc", "differs from the report's header-unit material");
            if (!header.at("source").is_null() && (!declared.contains("path") || report_path(declared.at("path"), directory, "headerUnits.path") != header.at("source")))
                report_error("conflict", "headerUnits.path", "differs from the report's header source");
            matched = true;
        }
        if (!matched) report_error("unit", "headerUnits", "dependency report header unit requires explicit material with the selected toolchain ABI: " + header.at("name").get<string>());
    }
    output["dependencyFacts"] = record;
    output["dependencyReportSchema"] = schema;
    return output;
}

} // namespace cx::msvc
