// SPDX-License-Identifier: Apache-2.0
#include "msvc_backend.hpp"
#include "msvc_dependency_report.hpp"
#include "msvc_module_dependency_scan.hpp"

#include <algorithm>
#include <cstdint>
#include <fstream>
#include <limits>
#include <set>
#include <sstream>
#include <string_view>
#include <system_error>
#include <utility>
#include <vector>

namespace cx::msvc {
namespace {
constexpr std::uintmax_t kMaxDependencyFileBytes = 16u * 1024u * 1024u;

[[noreturn]] void dependency_error(const string& code, const string& message) {
    fail(code, message);
}

string at(const string& where, const string& field) {
    return where + "." + field;
}

string require_string(const Json& value, const string& where) {
    if (!value.is_string()) {
        dependency_error("msvc_dependencies_type", where + " must be a string");
    }
    return value.get<string>();
}

Path resolve_path(const string& value, const Path& directory, const string& where) {
    if (value.empty()) {
        dependency_error("msvc_dependencies_path", where + " must not be empty");
    }
    try {
        const Path input = path(value);
        const Path resolved = input.is_absolute() ? input : directory / input;
        return resolved.lexically_normal();
    } catch (const std::exception& e) {
        dependency_error("msvc_dependencies_path", where + " is not a valid path: " + e.what());
    }
}

string normalized_path(const string& value, const Path& directory, const string& where) {
    try {
        return u8(resolve_path(value, directory, where));
    } catch (const std::exception& e) {
        dependency_error("msvc_dependencies_path", where + " could not be normalized: " + e.what());
    }
}

Json require_array_or_missing(const Json& data, const char* name, const string& where) {
    const auto it = data.find(name);
    if (it == data.end()) return Json::array();
    if (!it->is_array()) {
        dependency_error("msvc_dependencies_type", at(where, name) + " must be an array");
    }
    return *it;
}

void add_unique(Json& result, std::set<string>& seen, string value) {
    if (seen.insert(value).second) result.push_back(std::move(value));
}

Json parse_include(const Json& item, const Path& directory, const string& where) {
    string raw;
    if (item.is_string()) {
        raw = require_string(item, where);
    } else if (item.is_object()) {
        const auto it = item.find("Path");
        if (it == item.end()) {
            dependency_error("msvc_dependencies_shape", where + " object is missing Path");
        }
        raw = require_string(*it, at(where, "Path"));
    } else {
        dependency_error("msvc_dependencies_type", where + " must be a path string or object with Path");
    }
    return normalized_path(raw, directory, where);
}

Json parse_named_bmi(const Json& item, const char* name_field, const Path& directory,
                     const string& where) {
    if (!item.is_object()) {
        dependency_error("msvc_dependencies_type", where + " must be an object");
    }
    const auto name_it = item.find(name_field);
    const auto bmi_it = item.find("BMI");
    if (name_it == item.end()) {
        dependency_error("msvc_dependencies_shape", where + " is missing " + name_field);
    }
    if (bmi_it == item.end()) {
        dependency_error("msvc_dependencies_shape", where + " is missing BMI");
    }
    const string name = require_string(*name_it, at(where, name_field));
    const string bmi = require_string(*bmi_it, at(where, "BMI"));
    if (name.empty()) dependency_error("msvc_dependencies_value", at(where, name_field) + " must not be empty");
    Json result = Json::object();
    result["name"] = name;
    result["bmi"] = normalized_path(bmi, directory, at(where, "BMI"));
    return result;
}

Json parse_record(const Json& record, const Path& directory, std::size_t index) {
    const string where = "Data[" + std::to_string(index) + "]";
    if (!record.is_object()) {
        dependency_error("msvc_dependencies_type", where + " must be an object");
    }
    const auto source_it = record.find("Source");
    if (source_it == record.end()) {
        dependency_error("msvc_dependencies_shape", where + " is missing Source");
    }

    Json source = normalized_path(require_string(*source_it, at(where, "Source")), directory,
                                  at(where, "Source"));
    Json includes = Json::array();
    Json modules = Json::array();
    Json header_units = Json::array();
    std::set<string> seen_includes;
    std::set<string> seen_modules;
    std::set<string> seen_header_units;

    const Json include_items = require_array_or_missing(record, "Includes", where);
    for (std::size_t i = 0; i < include_items.size(); ++i) {
        const string item_where = "Includes[" + std::to_string(i) + "]";
        const string resolved = parse_include(include_items[i], directory, item_where).get<string>();
        add_unique(includes, seen_includes, resolved);
    }
    const Json module_items = require_array_or_missing(record, "ImportedModules", where);
    for (std::size_t i = 0; i < module_items.size(); ++i) {
        const string item_where = "ImportedModules[" + std::to_string(i) + "]";
        Json item = parse_named_bmi(module_items[i], "Name", directory, item_where);
        const string key = item["name"].get<string>() + "\n" + item["bmi"].get<string>();
        if (seen_modules.insert(key).second) modules.push_back(std::move(item));
    }
    const Json header_items = require_array_or_missing(record, "ImportedHeaderUnits", where);
    for (std::size_t i = 0; i < header_items.size(); ++i) {
        const string item_where = "ImportedHeaderUnits[" + std::to_string(i) + "]";
        Json item = parse_named_bmi(header_items[i], "Header", directory, item_where);
        const string key = item["name"].get<string>() + "\n" + item["bmi"].get<string>();
        if (seen_header_units.insert(key).second) header_units.push_back(std::move(item));
    }

    Json unsupported = Json::object();
    for (auto it = record.begin(); it != record.end(); ++it) {
        if (it.key() != "Source" && it.key() != "Includes" && it.key() != "ImportedModules" &&
            it.key() != "ImportedHeaderUnits") {
            unsupported[it.key()] = it.value();
        }
    }
    Json result = Json::object();
    result["source"] = std::move(source);
    result["includes"] = std::move(includes);
    result["modules"] = std::move(modules);
    result["headerUnits"] = std::move(header_units);
    result["unsupportedFields"] = std::move(unsupported);
    return result;
}
} // namespace

Json source_dependencies(const Path& file, const Path& directory) {
    std::error_code ec;
    const auto size = fs::file_size(file, ec);
    if (ec) {
        dependency_error("msvc_dependencies_read", "cannot read dependency file '" + u8(file) + "': " + ec.message());
    }
    if (size > kMaxDependencyFileBytes) {
        dependency_error("msvc_dependencies_limit", "dependency file exceeds the 16 MiB limit: '" + u8(file) + "'");
    }

    std::ifstream input(file, std::ios::binary);
    if (!input) {
        dependency_error("msvc_dependencies_read", "cannot open dependency file '" + u8(file) + "'");
    }
    std::string bytes;
    bytes.resize(static_cast<std::size_t>(size));
    if (size != 0) {
        input.read(bytes.data(), static_cast<std::streamsize>(bytes.size()));
        if (!input || static_cast<std::size_t>(input.gcount()) != bytes.size()) {
            dependency_error("msvc_dependencies_read", "dependency file changed or ended while reading: '" + u8(file) + "'");
        }
    }

    Json document;
    try {
        document = Json::parse(bytes);
    } catch (const Json::exception& e) {
        dependency_error("msvc_dependencies_json", "invalid dependency JSON in '" + u8(file) + "': " + e.what());
    }
    if (!document.is_object()) {
        dependency_error("msvc_dependencies_shape", "dependency document must be a JSON object");
    }
    const auto version_it = document.find("Version");
    if (version_it == document.end()) {
        dependency_error("msvc_dependencies_shape", "dependency document is missing Version");
    }
    if (!(version_it->is_number_integer() || version_it->is_number_unsigned() || version_it->is_string())) {
        dependency_error("msvc_dependencies_type", "Version must be an integer or string");
    }
    const auto data_it = document.find("Data");
    if (data_it == document.end()) {
        dependency_error("msvc_dependencies_shape", "dependency document is missing Data");
    }

    Json records = Json::array();
    if (data_it->is_object()) {
        records.push_back(parse_record(*data_it, directory, 0));
    } else if (data_it->is_array()) {
        if (data_it->empty()) {
            dependency_error("msvc_dependencies_shape", "Data array must contain at least one source record");
        }
        for (std::size_t i = 0; i < data_it->size(); ++i) {
            records.push_back(parse_record((*data_it)[i], directory, i));
        }
    } else {
        dependency_error("msvc_dependencies_type", "Data must be an object or an array of objects");
    }

    Json unsupported = Json::object();
    for (auto it = document.begin(); it != document.end(); ++it) {
        if (it.key() != "Version" && it.key() != "Data") unsupported[it.key()] = it.value();
    }
    Json result = Json::object();
    result["format"] = "cx-msvc-dependencies/1";
    result["version"] = *version_it;
    result["records"] = records;
    result["source"] = records.size() == 1 ? records[0]["source"] : Json::array();
    result["includes"] = Json::array();
    result["modules"] = Json::array();
    result["headerUnits"] = Json::array();
    std::set<string> seen_sources, seen_includes, seen_modules, seen_header_units;
    for (const auto& record : records) {
        if (result["source"].is_array())
            add_unique(result["source"], seen_sources, record["source"].get<string>());
        for (const auto& include : record["includes"]) {
            add_unique(result["includes"], seen_includes, include.get<string>());
        }
        for (const auto& module : record["modules"]) {
            const string key = module["name"].get<string>() + "\n" + module["bmi"].get<string>();
            if (seen_modules.insert(key).second) result["modules"].push_back(module);
        }
        for (const auto& unit : record["headerUnits"]) {
            const string key = unit["name"].get<string>() + "\n" + unit["bmi"].get<string>();
            if (seen_header_units.insert(key).second) result["headerUnits"].push_back(unit);
        }
    }
    result["producer"] = unsupported;
    result["unsupportedFields"] = unsupported;
    result["dependencyReport"] = parse_dependency_report(document, directory);
    // These are the compiler's recorded module edges, not source-text guesses.
    result["moduleScan"] = parse_module_dependency_scan(document, directory);
    result["modules"] = result.at("moduleScan").at("modules");
    result["headerUnits"] = result.at("moduleScan").at("headerUnits");
    return result;
}
} // namespace cx::msvc
