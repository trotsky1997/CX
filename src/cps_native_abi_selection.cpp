// SPDX-License-Identifier: Apache-2.0
#include "cps_native_abi_selection.hpp"
#include <algorithm>
#include <cctype>

namespace cx::cps {
namespace {
using std::string;

string lower(string value) {
    std::transform(value.begin(), value.end(), value.begin(),
        [](unsigned char c) { return static_cast<char>(std::tolower(c)); });
    return value;
}

string field(const Json& object, const char* key) {
    if (!object.is_object() || !object.contains(key) || !object.at(key).is_string()) return {};
    return lower(object.at(key).get<string>());
}

string architecture(const string& value) {
    if (value == "amd64" || value == "x64" || value == "x86_64") return "x86_64";
    if (value == "i386" || value == "i686" || value == "x86" || value == "win32") return "x86";
    if (value == "arm64" || value == "aarch64") return "aarch64";
    if (value == "arm" || value == "armv7" || value == "armv7l") return "arm";
    if (value == "riscv64" || value == "ppc64" || value == "ppc64le" || value == "wasm32" || value == "wasm64") return value;
    return {};
}

string abi(const string& value) {
    if (value == "msvc" || value == "msvc++") return "msvc";
    if (value == "itanium" || value == "gnu" || value == "gcc" || value == "clang-itanium") return "itanium";
    if (value == "c" || value == "c-only") return "c";
    return {};
}

string crt(const string& value) {
    if (value == "/md" || value == "md") return "md";
    if (value == "/mdd" || value == "mdd") return "mdd";
    if (value == "/mt" || value == "mt") return "mt";
    if (value == "/mtd" || value == "mtd") return "mtd";
    if (value == "none") return "none";
    return {};
}

string configuration(const string& value) {
    if (value == "debug" || value == "dev") return "debug";
    if (value == "release" || value == "relwithdebinfo" || value == "minsizerel") return value;
    return {};
}

string role(const string& value) {
    if (value == "static" || value == "static-library" || value == "archive") return "static";
    if (value == "shared" || value == "shared-library" || value == "dylib") return "shared";
    if (value == "import" || value == "import-library") return "import";
    return {};
}

void compare(NativeAbiResult& result, const char* name, const string& left, const string& right) {
    if (left.empty() || right.empty()) {
        if (result.status != NativeAbiStatus::incompatible) result.status = NativeAbiStatus::unknown;
        result.reasons.push_back(string(name) + " is missing or unrecognized");
    } else if (left != right) {
        result.status = NativeAbiStatus::incompatible;
        result.reasons.push_back(string(name) + " differs");
    }
}

const Json& metadata(const Json& component) {
    static const Json absent = nullptr;
    if (!component.is_object() || !component.contains("x_cx_native_abi")) return absent;
    return component.at("x_cx_native_abi");
}
} // namespace

NativeAbiResult native_abi_compatibility(const Json& component, const Json& target) {
    NativeAbiResult result;
    const string type = field(component, "type");
    if (type == "interface") {
        result.status = NativeAbiStatus::compatible;
        return result;
    }
    const Json& native = metadata(component);
    string declared_role = role(field(native, "role"));
    string type_role = role(type);
    // CPS archive can contain an import library. Its explicit role takes precedence.
    if (type == "archive" && declared_role == "import") type_role = "import";
    if (type_role.empty() && type != "module") {
        result.reasons.push_back("component type is missing or unrecognized");
        return result;
    }
    if (type == "module") {
        result.status = NativeAbiStatus::incompatible;
        result.reasons.push_back("module is not a link library");
        return result;
    }
    result.status = NativeAbiStatus::compatible;
    if (!declared_role.empty() && declared_role != type_role) {
        result.status = NativeAbiStatus::incompatible;
        result.reasons.push_back("declared role conflicts with component type");
    }
    if (declared_role.empty()) declared_role = type_role;
    compare(result, "role", declared_role, role(field(target, "role")));
    compare(result, "architecture", architecture(field(native, "architecture")), architecture(field(target, "architecture")));
    const string source_abi = abi(field(native, "abi"));
    const string target_abi = abi(field(target, "abi"));
    compare(result, "abi", source_abi, target_abi);
    // A declared CRT or configuration is always a constraint. MSVC binaries
    // require both, including when the declarations are absent.
    if (source_abi == "msvc" || target_abi == "msvc" ||
        !field(native, "crt").empty() || !field(target, "crt").empty()) {
        const string source_crt = crt(field(native, "crt"));
        const string target_crt = crt(field(target, "crt"));
        compare(result, "crt", source_crt, target_crt);
        const string source_config = configuration(field(native, "configuration"));
        const string target_config = configuration(field(target, "configuration"));
        compare(result, "configuration", source_config, target_config);
        // CRT is an independent explicit choice. MSVC can use /MD in a dev
        // build or /MDd in a release build; compare the actual producer and
        // consumer identities without inventing a configuration-to-CRT rule.
    } else if (!field(native, "configuration").empty() || !field(target, "configuration").empty()) {
        compare(result, "configuration", configuration(field(native, "configuration")), configuration(field(target, "configuration")));
    }
    // Toolset identities are opaque. An explicitly declared producer toolset
    // requires an explicit matching consumer identity. A consumer toolset alone
    // does not imply a producer toolset requirement.
    const string source_toolset = field(native, "toolset");
    if (!source_toolset.empty()) compare(result, "toolset", source_toolset, field(target, "toolset"));
    return result;
}

NativeAbiSelection select_native_abi(const std::vector<Json>& components, const Json& target) {
    NativeAbiSelection selection;
    bool unknown = false;
    for (std::size_t i = 0; i < components.size(); ++i) {
        auto result = native_abi_compatibility(components[i], target);
        if (result.status == NativeAbiStatus::unknown) unknown = true;
        const bool compatible = result.status == NativeAbiStatus::compatible;
        selection.candidates.push_back(std::move(result));
        if (compatible) {
            selection.status = NativeAbiStatus::compatible;
            selection.index = i;
            return selection;
        }
    }
    selection.status = components.empty() || unknown ? NativeAbiStatus::unknown : NativeAbiStatus::incompatible;
    return selection;
}
} // namespace cx::cps
