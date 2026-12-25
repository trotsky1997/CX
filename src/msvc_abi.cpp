// SPDX-License-Identifier: Apache-2.0
#include "msvc_backend.hpp"

#include <algorithm>
#include <array>
#include <cctype>
#include <set>
#include <string_view>
#include <utility>
#include <vector>

namespace cx::msvc {
namespace {

[[noreturn]] void invalid(const string& message) {
    fail("invalid-abi-profile", message);
}

string required_string(const Json& object, std::string_view key, const string& where) {
    if (!object.is_object()) invalid(where + " must be an object");
    const auto it = object.find(string(key));
    if (it == object.end() || !it->is_string()) {
        invalid(where + "." + string(key) + " must be a string");
    }
    const string value = it->get<string>();
    if (value.empty()) invalid(where + "." + string(key) + " must not be empty");
    if (value.find_first_not_of(" \t\r\n\v\f") == string::npos)
        invalid(where + "." + string(key) + " must not be blank");
    return value;
}

bool optional_bool(const Json& object, std::string_view key, bool fallback, const string& where) {
    const auto it = object.find(string(key));
    if (it == object.end()) return fallback;
    if (!it->is_boolean()) invalid(where + "." + string(key) + " must be a boolean");
    return it->get<bool>();
}

bool contains(const std::array<std::string_view, 3>& values, const string& value) {
    return std::find(values.begin(), values.end(), value) != values.end();
}

string normalize_runtime(const string& runtime) {
    if (runtime == "MD" || runtime == "MDd" || runtime == "MT" || runtime == "MTd") return runtime;
    invalid("runtime must be one of MD, MDd, MT, or MTd");
}

} // namespace

Json abi_profile(const Json& request) {
    if (!request.is_object()) invalid("request must be an object");

    const string target = required_string(request, "target", "request");
    if (target != "x64" && target != "x86" && target != "arm64") {
        invalid("target must be x64, x86, or arm64");
    }

    const string family = required_string(request, "family", "request");
    constexpr std::array<std::string_view, 3> families{"msvc", "clang-cl", "cxc-msvc"};
    if (!contains(families, family)) invalid("family must be msvc, clang-cl, or cxc-msvc");

    const string toolset_version = required_string(request, "toolsetVersion", "request");
    const string runtime = normalize_runtime(required_string(request, "runtime", "request"));
    const bool debug = optional_bool(request, "debug", runtime == "MDd" || runtime == "MTd", "request");
    const bool exceptions = optional_bool(request, "exceptions", true, "request");
    const bool rtti = optional_bool(request, "rtti", true, "request");

    const bool runtime_debug = runtime == "MDd" || runtime == "MTd";
    if (debug != runtime_debug) {
        invalid("debug conflicts with the debug suffix of runtime");
    }

    const auto packages_it = request.find("packages");
    if (packages_it == request.end() || !packages_it->is_array()) {
        invalid("packages must be an array of declared package objects");
    }

    Json packages = Json::array();
    Json observations = Json::array();
    bool needs_boundary_contract = false;
    std::set<string> names;

    for (std::size_t index = 0; index < packages_it->size(); ++index) {
        const Json& item = (*packages_it)[index];
        const string where = "packages[" + std::to_string(index) + "]";
        const string name = required_string(item, "name", where);
        if (!names.insert(name).second) invalid(where + " duplicates package name " + name);
        const string kind = required_string(item, "libraryKind", where);
        if (kind != "static" && kind != "import" && kind != "header-only" && kind != "object") {
            invalid(where + ".libraryKind must be static, import, header-only, or object");
        }

        Json declared = Json::object();
        declared["name"] = name;
        declared["libraryKind"] = kind;
        if (const auto it = item.find("path"); it != item.end()) {
            if (!it->is_string() || it->get<string>().empty()) invalid(where + ".path must be a non-empty string");
            declared["path"] = it->get<string>();
        }

        bool boundary = false;
        if (const auto it = item.find("crossesDllBoundary"); it != item.end()) {
            if (!it->is_boolean()) invalid(where + ".crossesDllBoundary must be a boolean");
            boundary = it->get<bool>();
        }
        const bool stl = optional_bool(item, "usesStlAcrossBoundary", false, where);
        const bool allocator = optional_bool(item, "sharesAllocatorState", false, where);
        const bool exception_objects = optional_bool(item, "passesExceptionObjects", false, where);
        if ((stl || allocator || exception_objects) && !boundary) {
            invalid(where + " declares cross-DLL C++ boundary behavior without crossesDllBoundary=true");
        }
        if (boundary) {
            needs_boundary_contract = true;
            declared["crossesDllBoundary"] = true;
            declared["usesStlAcrossBoundary"] = stl;
            declared["sharesAllocatorState"] = allocator;
            declared["passesExceptionObjects"] = exception_objects;
            const auto contract = item.find("boundaryContract");
            if (contract == item.end() || !contract->is_string() ||
                contract->get_ref<const string&>().find_first_not_of(" \t\r\n\v\f") == string::npos) {
                observations.push_back({{"level", "warning"}, {"code", "boundary-contract-required"},
                    {"package", name}, {"message", "A declared cross-DLL boundary needs an explicit boundaryContract describing ownership, allocation, and exception rules."}});
                declared["boundaryContractRequired"] = true;
            } else {
                declared["boundaryContract"] = contract->get<string>();
                declared["boundaryContractRequired"] = false;
            }
            if (stl || allocator || exception_objects) {
                observations.push_back({{"level", "warning"}, {"code", "cross-dll-cpp-abi-sensitive"},
                    {"package", name}, {"message", "STL types, allocator state, or exception objects cross a DLL boundary; compatible declarations and an explicit boundary contract are required."}});
            }
        } else {
            declared["crossesDllBoundary"] = false;
        }
        packages.push_back(std::move(declared));
    }

    if (family == "cxc-msvc") {
        observations.push_back({{"level", "warning"}, {"code", "cxc-compatibility-unproven"},
            {"message", "The cxc-msvc family label is a declaration only and does not establish MSVC ABI compatibility."}});
    }

    Json tuple = {
        {"target", target},
        {"family", family},
        {"toolsetVersion", toolset_version},
        {"runtime", runtime},
        {"debug", debug},
        {"crt", runtime == "MD" || runtime == "MDd" ? "dynamic" : "static"},
        {"exceptions", exceptions},
        {"rtti", rtti}
    };

    return Json{
        {"format", "cx-msvc-abi/1"},
        {"abi", tuple},
        {"packages", std::move(packages)},
        {"compatibility", {
            {"declaredTuple", tuple},
            {"observations", std::move(observations)},
            {"crossDllBoundaryContractRequired", needs_boundary_contract},
            {"binaryInspected", false},
            {"abiProven", false}
        }}
    };
}

} // namespace cx::msvc
