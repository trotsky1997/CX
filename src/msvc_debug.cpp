// SPDX-License-Identifier: Apache-2.0
#include "msvc_backend.hpp"

#include <algorithm>
#include <cctype>
#include <filesystem>
#include <set>
#include <string>
#include <utility>
#include <vector>

namespace cx::msvc {
namespace {

[[noreturn]] void invalid(const string& message) {
    fail("invalid-debug-configuration", message);
}

string required_string(const Json& object, const char* key, const string& context) {
    if (!object.is_object() || !object.contains(key) || !object.at(key).is_string()) {
        invalid(context + " requires string field '" + key + "'");
    }
    const string value = object.at(key).get<string>();
    if (value.empty()) invalid(context + " field '" + key + "' must not be empty");
    return value;
}

string optional_string(const Json& object, const char* key, const string& fallback,
                       const string& context) {
    if (!object.is_object() || !object.contains(key) || object.at(key).is_null()) return fallback;
    if (!object.at(key).is_string()) invalid(context + " field '" + key + "' must be a string");
    return object.at(key).get<string>();
}

Json optional_string_array(const Json& object, const char* key, const string& context) {
    if (!object.is_object() || !object.contains(key) || object.at(key).is_null()) return Json::array();
    if (!object.at(key).is_array()) invalid(context + " field '" + key + "' must be an array");
    Json result = Json::array();
    for (const auto& value : object.at(key)) {
        if (!value.is_string()) invalid(context + " field '" + key + "' must contain only strings");
        result.push_back(value);
    }
    return result;
}

Json environment_object(const Json& target) {
    if (!target.contains("environment") || target.at("environment").is_null()) return Json::object();
    if (!target.at("environment").is_object()) invalid("target field 'environment' must be an object");
    Json result = Json::object();
    for (auto it = target.at("environment").begin(); it != target.at("environment").end(); ++it) {
        if (!it.value().is_string()) invalid("target environment values must be strings");
        result[it.key()] = it.value();
    }
    return result;
}

string lower_ascii(string value) {
    std::transform(value.begin(), value.end(), value.begin(),
                   [](unsigned char c) { return static_cast<char>(std::tolower(c)); });
    return value;
}

Json source_mappings(const Json& target) {
    Json mappings = Json::array();
    if (!target.contains("sourceMap") || target.at("sourceMap").is_null()) return mappings;
    const Json& input = target.at("sourceMap");
    if (!input.is_object()) invalid("target field 'sourceMap' must be an object");
    for (auto it = input.begin(); it != input.end(); ++it) {
        if (!it.value().is_string() || it.key().empty() || it.value().get<string>().empty()) {
            invalid("sourceMap must map non-empty source prefixes to non-empty local paths");
        }
        mappings.push_back(Json{{"from", it.key()}, {"to", it.value()}});
    }
    return mappings;
}

string architecture(const Json& toolchain, const Json& target) {
    string arch = optional_string(target, "architecture", "", "target");
    if (arch.empty() && toolchain.is_object()) arch = optional_string(toolchain, "target", "", "toolchain");
    if (arch.empty()) arch = "x64";
    arch = lower_ascii(arch);
    if (arch != "x86" && arch != "x64" && arch != "arm" && arch != "arm64") {
        invalid("target architecture must be x86, x64, arm, or arm64");
    }
    return arch;
}

} // namespace

Json debug_configuration(const Json& toolchain, const Json& target) {
    if (!target.is_object()) invalid("debug target must be an object");
    const string program = required_string(target, "program", "target");
    const string backend = lower_ascii(required_string(target, "debugger", "target"));
    if (backend != "msvc" && backend != "cppvsdbg" && backend != "lldb" &&
        backend != "codelldb" && backend != "gdb") {
        invalid("debugger must explicitly select msvc/cppvsdbg, lldb/codelldb, or gdb");
    }

    const string cwd = optional_string(target, "cwd", ".", "target");
    const string name = optional_string(target, "name", "Debug " + program, "target");
    const string arch = architecture(toolchain, target);
    const Json args = optional_string_array(target, "args", "target");
    const Json env = environment_object(target);
    const Json mappings = source_mappings(target);
    const string type = (backend == "msvc" || backend == "cppvsdbg") ? "cppvsdbg" :
                        (backend == "gdb") ? "cppdbg" : "lldb";

    Json configuration = {
        {"name", name},
        {"type", type},
        {"request", "launch"},
        {"program", program},
        {"cwd", cwd},
        {"args", args},
        {"environment", env},
        {"targetArchitecture", arch},
        {"sourceMap", mappings},
        {"stopAtEntry", false},
        {"externalConsole", false}
    };

    if (backend == "msvc" || backend == "cppvsdbg") {
        configuration["MIMode"] = "";
        if (target.contains("pdb") && !target.at("pdb").is_null()) {
            if (!target.at("pdb").is_string()) invalid("target field 'pdb' must be a string");
            configuration["symbolSearchPath"] = target.at("pdb").get<string>();
        }
    } else {
        configuration["MIMode"] = backend == "gdb" ? "gdb" : "lldb";
        if (target.contains("pdb") && !target.at("pdb").is_null()) {
            invalid("PDB paths are only emitted for the MSVC debugger backend");
        }
    }

    Json adapter = Json::object();
    if (backend == "msvc" || backend == "cppvsdbg") {
        adapter = {{"id", "cppvsdbg"}, {"installation", "Microsoft C/C++ extension or compatible VS Code adapter"},
                   {"redistribution", "Adapter availability and redistribution are governed by Microsoft's terms; this output does not bundle it."}};
    } else if (backend == "codelldb" || backend == "lldb") {
        adapter = {{"id", "lldb"}, {"installation", backend == "codelldb" ? "CodeLLDB VS Code extension" : "An LLDB-compatible VS Code debug adapter"},
                   {"redistribution", "Install and redistribution rights depend on the selected adapter and its license."}};
    } else {
        adapter = {{"id", "gdb"}, {"installation", "GDB plus a VS Code C/C++ debug adapter"},
                   {"redistribution", "Install and redistribution rights depend on the selected GDB distribution and adapter license."}};
    }

    Json support = "native backend selected explicitly; no working debugger was detected or tested";
    if (backend != "msvc" && toolchain.is_object() && toolchain.contains("capabilities") &&
        toolchain.at("capabilities").is_object()) {
        const string key = backend == "gdb" ? "gdbPdb" : "lldbPdb";
        if (toolchain.at("capabilities").contains(key) && toolchain.at("capabilities").at(key).is_boolean()) {
            support = toolchain.at("capabilities").at(key).get<bool>()
                ? "PDB support declared by the supplied toolchain capability; not independently verified"
                : "PDB support explicitly declared unavailable by the supplied toolchain capability";
        } else {
            support = "PDB compatibility is unspecified; no compatibility is assumed";
        }
    }

    return Json{
        {"format", "cx-msvc-debug/1"},
        {"configurations", Json::array({configuration})},
        {"adapterRequirements", Json::array({adapter})},
        {"sourceMappings", mappings},
        {"symbols", {{"pdb", optional_string(target, "pdb", "", "target")}, {"externalBackendPdbSupport", support}}},
        {"artifactPolicy", "program and symbol paths are project declarations; paths are not checked and no program is launched"}
    };
}

} // namespace cx::msvc
