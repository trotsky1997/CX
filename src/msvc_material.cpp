// SPDX-License-Identifier: Apache-2.0
#include "msvc_material.hpp"

#include <algorithm>
#include <cctype>
#include <stdexcept>

namespace cx::msvc {
namespace {

[[noreturn]] void invalid(const string& message) {
    throw std::invalid_argument("MSVC dependency material: " + message);
}

const Json& required(const Json& object, const char* key, const string& where) {
    if (!object.is_object() || !object.contains(key) || object.at(key).is_null())
        invalid(where + " is missing " + key);
    return object.at(key);
}

string required_string(const Json& object, const char* key, const string& where) {
    const Json& value = required(object, key, where);
    if (!value.is_string() || value.get<string>().empty())
        invalid(where + "." + key + " must be a non-empty string");
    return value.get<string>();
}

string lower(string value) {
    std::transform(value.begin(), value.end(), value.begin(),
                   [](unsigned char c) { return static_cast<char>(std::tolower(c)); });
    return value;
}

bool within(const Path& path, const Path& root) {
    auto p = path.begin();
    for (auto r = root.begin(); r != root.end(); ++r, ++p)
        if (p == path.end() || *p != *r) return false;
    return true;
}

string material_path(const Json& value, const Path& root, const string& label) {
    if (!value.is_string() || value.get<string>().empty())
        invalid(label + " must be a non-empty path string");
    Path path = cx::path(value.get<string>());
    Path normalized_root = root.lexically_normal();
    if (!path.is_absolute()) path = normalized_root / path;
    path = path.lexically_normal();
    if (!within(path, normalized_root)) invalid(label + " escapes the supplied root");
    return u8(path);
}

Json path_array(const Json& dependency, const char* key, const Path& root) {
    const Json& values = required(dependency, key, "dependency");
    if (!values.is_array()) invalid(string("dependency.") + key + " must be an array");
    Json result = Json::array();
    for (const auto& value : values) result.push_back(material_path(value, root, string("dependency.") + key));
    return result;
}

} // namespace

Json material_input(const Json& dependency, const Json& requiredProfile, const Path& root) {
    if (!dependency.is_object()) invalid("dependency must be an object");
    if (!requiredProfile.is_object()) invalid("required profile must be an object");

    const string name = required_string(dependency, "name", "dependency");
    const string kind = required_string(dependency, "kind", "dependency");
    if (kind != "static" && kind != "shared") invalid("kind must be static or shared");

    const Json& abi = required(dependency, "abi", "dependency");
    if (!abi.is_object()) invalid("dependency.abi must be an object");
    if (abi.contains("family") && abi.at("family") != "msvc") invalid("dependency backend family must be msvc");
    if (abi.contains("runtime") && abi.contains("crt") && abi.at("runtime") != abi.at("crt")) invalid("conflicting runtime and CRT fields");
    Json identity = Json::object();
    for (const char* field : {"target", "crt", "toolsetVersion", "sdkVersion", "configuration"}) {
        const string actual = required_string(abi, field, "dependency.abi");
        const string expected = required_string(requiredProfile, field, "required profile");
        const string actual_lower = lower(actual);
        if (actual != expected) invalid(string("ABI mismatch for ") + field);
        if (actual_lower.find("mingw") != string::npos || actual_lower.find("gnu") != string::npos ||
            actual_lower.find("linux") != string::npos || actual_lower.find("gcc") != string::npos ||
            actual_lower.find("clang") != string::npos)
            invalid(string("foreign ABI in ") + field);
        identity[field] = actual;
    }

    const string link_library = material_path(required(dependency, "linkLibrary", "dependency"), root,
                                              "dependency.linkLibrary");
    Json link_libraries = Json::array({Json{{"path", link_library},
                                            {"kind", kind == "static" ? "static" : "import"}}});
    Json runtime_files = Json::array();
    if (dependency.contains("runtimeDll") && !dependency.at("runtimeDll").is_null()) {
        if (kind != "shared") invalid("runtimeDll is only valid for shared dependencies");
        runtime_files.push_back(material_path(dependency.at("runtimeDll"), root, "dependency.runtimeDll"));
    }

    return Json{{"name", name}, {"identity", identity}, {"linkLibraries", link_libraries},
                {"runtimeFiles", runtime_files}, {"includes", path_array(dependency, "includes", root)},
                {"libraryDirectories", path_array(dependency, "libraryDirectories", root)}};
}
} // namespace cx::msvc
