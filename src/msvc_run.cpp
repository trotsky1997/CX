// SPDX-License-Identifier: Apache-2.0
#include "backend_extensions.hpp"
#include "native_api.hpp"
#include "msvc_runtime_integration.hpp"

#include <algorithm>
#include <cctype>
#include <cstdint>
#include <limits>
#include <map>
#include <optional>
#include <set>
#include <string>
#include <string_view>
#include <utility>
#include <vector>

namespace cx::msvc {
namespace {

[[noreturn]] void run_error(const std::string& message) {
    cx::fail("msvc-run", message);
}

bool has_control(std::string_view value) {
    return std::any_of(value.begin(), value.end(), [](unsigned char c) {
        return c == 0 || c == '\r' || c == '\n' || c < 0x20 || c == 0x7f;
    });
}

std::string required_string(const Json& object, const char* key, const char* where) {
    const auto it = object.find(key);
    if (it == object.end() || !it->is_string()) {
        run_error(std::string(where) + " must contain string field '" + key + "'");
    }
    auto value = it->get<std::string>();
    if (value.empty() || has_control(value)) {
        run_error(std::string(where) + " field '" + key + "' is empty or contains a control character");
    }
    return value;
}

std::string lower_ascii(std::string value) {
    std::transform(value.begin(), value.end(), value.begin(), [](unsigned char c) {
        return static_cast<char>(std::tolower(c));
    });
    return value;
}

std::string normalize_arch(std::string value) {
    value = lower_ascii(std::move(value));
    if (value == "amd64" || value == "x64" || value == "x86_64") return "x64";
    if (value == "win32" || value == "i386" || value == "i686" || value == "x86") return "x86";
    if (value == "arm64" || value == "aarch64") return "arm64";
    if (value == "arm") return "arm";
    return value;
}

bool architecture_compatible(const Json& tc, const std::string& host, const std::string& target) {
    if (host == target) return true;
    // A descriptor may explicitly document host emulation. Accepted forms are a
    // boolean for general emulation or a list naming emulated target architectures.
    const auto it = tc.find("hostEmulation");
    if (it == tc.end()) return false;
    if (it->is_boolean()) return it->get<bool>();
    if (it->is_array()) {
        return std::any_of(it->begin(), it->end(), [&](const Json& item) {
            return item.is_string() && normalize_arch(item.get<std::string>()) == target;
        });
    }
    if (it->is_object()) {
        const auto enabled = it->find("enabled");
        if (enabled == it->end() || !enabled->is_boolean() || !enabled->get<bool>()) return false;
        const auto targets = it->find("targets");
        if (targets == it->end()) return false;
        if (targets->is_string()) return normalize_arch(targets->get<std::string>()) == target;
        if (targets->is_array()) {
            return std::any_of(targets->begin(), targets->end(), [&](const Json& item) {
                return item.is_string() && normalize_arch(item.get<std::string>()) == target;
            });
        }
    }
    return false;
}

Strings checked_arguments(const Json& value, const char* where) {
    if (!value.is_array()) run_error(std::string(where) + " must be an array of strings");
    Strings result;
    result.reserve(value.size());
    for (const auto& item : value) {
        if (!item.is_string()) run_error(std::string(where) + " must contain only strings");
        auto argument = item.get<std::string>();
        if (has_control(argument)) run_error(std::string(where) + " contains an argument with a control character");
        result.push_back(std::move(argument));
    }
    return result;
}

Json checked_environment(const Json& value, const char* where) {
    if (!value.is_object()) run_error(std::string(where) + " must be an object");
    Json result = Json::object();
    for (auto it = value.begin(); it != value.end(); ++it) {
        const std::string key = it.key();
        if (key.empty() || has_control(key) || key.find('=') != std::string::npos) {
            run_error(std::string(where) + " contains an invalid environment variable name");
        }
        if (!it.value().is_string()) run_error(std::string(where) + " values must be strings");
        const auto content = it.value().get<std::string>();
        if (has_control(content)) run_error(std::string(where) + " contains a value with a control character");
        result[key] = content;
    }
    return result;
}

} // namespace

Json run_action(const Json& toolchain, const Json& target, const Strings& arguments) {
    if (!toolchain.is_object() || !target.is_object()) {
        run_error("toolchain and target must be JSON objects");
    }
    const auto format = toolchain.find("format");
    if (format == toolchain.end() || !format->is_string() ||
        format->get<std::string>() != "cx-msvc-toolchain/1") {
        run_error("toolchain descriptor has an unsupported format");
    }
    const auto kind = required_string(target, "kind", "target");
    if (lower_ascii(kind) != "app") {
        run_error("only app targets can be run; libraries and DLLs are not executable targets");
    }

    const auto host_arch = normalize_arch(required_string(toolchain, "host", "toolchain"));
    const auto target_arch = normalize_arch(required_string(toolchain, "target", "toolchain"));
    if (!architecture_compatible(toolchain, host_arch, target_arch)) {
        run_error("toolchain host and target architectures differ and no matching host emulation is documented");
    }

    const auto output = required_string(target, "output", "target");
    const auto directory = required_string(target, "directory", "target");
    const auto working_directory = fs::absolute(cx::path(directory)).lexically_normal();
    Path executable = cx::path(output);
    if (executable.is_relative()) executable = working_directory / executable;
    if (executable.extension().empty() || lower_ascii(cx::u8(executable.extension())) != ".exe") {
        run_error("app target output must name a Windows .exe executable");
    }

    Strings selected_arguments;
    if (target.contains("api")) {
        selected_arguments = native_app_arguments(target, arguments);
        for (const auto& argument : selected_arguments)
            if (has_control(argument)) run_error("cx-api arguments contain a control character");
    } else if (!arguments.empty()) {
        selected_arguments = arguments;
        for (const auto& argument : selected_arguments) {
            if (has_control(argument)) run_error("caller arguments contain a control character");
        }
    } else {
        const auto it = target.find("arguments");
        if (it != target.end()) selected_arguments = checked_arguments(*it, "target.arguments");
    }

    Json environment = Json::object();
    const auto base_environment = toolchain.find("environment");
    if (base_environment == toolchain.end()) run_error("toolchain descriptor is missing environment");
    environment = checked_environment(*base_environment, "toolchain.environment");
    const auto override_environment = target.find("environment");
    if (override_environment != target.end()) {
        const auto overrides = checked_environment(*override_environment, "target.environment");
        for (auto it = overrides.begin(); it != overrides.end(); ++it) environment[it.key()] = it.value();
    }
    string runtime_path;
    for (const auto& item : target.value("runtimeDirectories", Json::array())) {
        if (!item.is_string() || item.get<string>().empty() || has_control(item.get<string>()))
            run_error("runtimeDirectories must contain explicit directory strings");
        const auto selected = cx::path(item.get<string>());
        const auto resolved = (selected.is_absolute() ? selected : working_directory / selected).lexically_normal();
        if (!runtime_path.empty()) runtime_path += ';';
        runtime_path += cx::u8(resolved);
    }
    if (!runtime_path.empty()) {
        string previous;
        Strings path_keys;
        for (const auto& [name, value] : environment.items())
            if (lower_ascii(name) == "path") { previous = value.get<string>(); path_keys.push_back(name); }
        for (const auto& name : path_keys) environment.erase(name);
        if (!previous.empty()) runtime_path += ";" + previous;
        environment["PATH"] = runtime_path;
    }

    Json action = {
        {"format", "cx-msvc-action/1"},
        {"kind", "program"},
        {"program", cx::u8(executable)},
        {"arguments", selected_arguments},
        {"directory", cx::u8(working_directory)},
        {"environment", std::move(environment)},
        {"inputs", Json::array()},
        {"outputs", Json::array()}
    };
    if (target.contains("runtimeStage")) action["metadata"]["runtimeStaging"] = runtime_stage_request(target);
    return action;
}
int run_target(const Json& toolchain, const Json& target, const Strings& arguments) {
    return execute_action(run_action(toolchain, target, arguments));
}

} // namespace cx::msvc
