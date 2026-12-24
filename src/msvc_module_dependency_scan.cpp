// SPDX-License-Identifier: Apache-2.0
#include "msvc_module_dependency_scan.hpp"

#include <set>
#include <utility>

namespace cx::msvc {
namespace {

[[noreturn]] void scan_error(const string& code, const string& message) {
    fail(code, message);
}

string scan_string(const Json& value, const string& where) {
    if (!value.is_string()) {
        scan_error("msvc_dependencies_type", where + " must be a string");
    }
    return value.get<string>();
}

string scan_path(const string& value, const Path& directory, const string& where) {
    if (value.empty()) {
        scan_error("msvc_dependencies_path", where + " must not be empty");
    }
    try {
        const Path input = path(value);
        const Path resolved = input.is_absolute() ? input : directory / input;
        return u8(resolved.lexically_normal());
    } catch (const std::exception& e) {
        scan_error("msvc_dependencies_path", where + " is not a valid path: " + e.what());
    }
}

const Json& scan_required(const Json& object, const char* field, const string& where) {
    const auto it = object.find(field);
    if (it == object.end()) {
        scan_error("msvc_dependencies_shape", where + " is missing " + field);
    }
    return *it;
}

Json scan_rows(const Json& record, const char* field, const char* name_field,
               const Path& directory, const string& where) {
    const auto it = record.find(field);
    Json rows = Json::array();
    if (it == record.end()) return rows;
    const string field_where = where + "." + field;
    if (!it->is_array()) {
        scan_error("msvc_dependencies_type", field_where + " must be an array");
    }
    std::set<std::pair<string, string>> seen;
    for (std::size_t i = 0; i < it->size(); ++i) {
        const Json& entry = (*it)[i];
        const string entry_where = field_where + "[" + std::to_string(i) + "]";
        if (!entry.is_object()) {
            scan_error("msvc_dependencies_type", entry_where + " must be an object");
        }
        const string name = scan_string(scan_required(entry, name_field, entry_where),
                                        entry_where + "." + name_field);
        if (name.empty()) {
            scan_error("msvc_dependencies_value", entry_where + "." + name_field + " must not be empty");
        }
        const string bmi = scan_path(scan_string(scan_required(entry, "BMI", entry_where),
                                                 entry_where + ".BMI"), directory, entry_where + ".BMI");
        if (seen.emplace(name, bmi).second) {
            Json row = Json::object();
            row["name"] = name;
            row["bmi"] = bmi;
            rows.push_back(std::move(row));
        }
    }
    return rows;
}

Json scan_record(const Json& record, const Path& directory, std::size_t index) {
    const string where = "Data[" + std::to_string(index) + "]";
    if (!record.is_object()) {
        scan_error("msvc_dependencies_type", where + " must be an object");
    }
    Json result = Json::object();
    result["source"] = scan_path(scan_string(scan_required(record, "Source", where), where + ".Source"),
                                 directory, where + ".Source");
    result["provides"] = nullptr;
    const auto provided = record.find("ProvidedModule");
    if (provided != record.end()) {
        const string name = scan_string(*provided, where + ".ProvidedModule");
        if (!name.empty()) result["provides"] = name;
    }
    result["modules"] = scan_rows(record, "ImportedModules", "Name", directory, where);
    result["headerUnits"] = scan_rows(record, "ImportedHeaderUnits", "Header", directory, where);
    return result;
}

void merge_rows(Json& rows, const Json& incoming, std::set<std::pair<string, string>>& seen) {
    for (const auto& row : incoming) {
        if (seen.emplace(row["name"].get<string>(), row["bmi"].get<string>()).second) {
            rows.push_back(row);
        }
    }
}

} // namespace

Json parse_module_dependency_scan(const Json& document, const Path& directory) {
    if (!document.is_object()) {
        scan_error("msvc_dependencies_shape", "dependency document must be a JSON object");
    }
    const Json& version = scan_required(document, "Version", "dependency document");
    if (!(version.is_number_integer() || version.is_number_unsigned() || version.is_string())) {
        scan_error("msvc_dependencies_type", "Version must be an integer or string");
    }
    const Json& data = scan_required(document, "Data", "dependency document");
    Json result = Json::object();
    result["format"] = "cx-msvc-module-dependency-scan/1";
    result["version"] = version;
    result["records"] = Json::array();
    result["modules"] = Json::array();
    result["headerUnits"] = Json::array();
    std::set<std::pair<string, string>> seen_modules, seen_headers;
    auto append = [&](const Json& entry, std::size_t index) {
        Json record = scan_record(entry, directory, index);
        merge_rows(result["modules"], record["modules"], seen_modules);
        merge_rows(result["headerUnits"], record["headerUnits"], seen_headers);
        result["records"].push_back(std::move(record));
    };
    if (data.is_object()) {
        append(data, 0);
    } else if (data.is_array()) {
        if (data.empty()) scan_error("msvc_dependencies_shape", "Data array must contain at least one source record");
        for (std::size_t i = 0; i < data.size(); ++i) append(data[i], i);
    } else {
        scan_error("msvc_dependencies_type", "Data must be an object or an array of objects");
    }
    return result;
}

} // namespace cx::msvc
