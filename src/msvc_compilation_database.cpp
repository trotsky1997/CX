// SPDX-License-Identifier: Apache-2.0
#include "cx.hpp"
#include "backend_extensions.hpp"
#include "msvc_response_import.hpp"

#include <algorithm>
#include <cstddef>
#include <filesystem>
#include <set>
#include <string>
#include <string_view>
#include <utility>
#include <vector>

namespace cx::msvc {
namespace {

constexpr std::size_t max_actions = 100000;
constexpr std::size_t max_inputs_per_action = 4096;
constexpr std::size_t max_total_inputs = 500000;

[[noreturn]] void invalid_plan(std::string_view detail) {
    cx::fail("invalid_compilation_plan", std::string(detail));
}

bool has_field(const Json& value, std::string_view key) {
    return value.is_object() && value.contains(std::string(key));
}

const Json* field(const Json& value, std::string_view key) {
    if (!has_field(value, key)) return nullptr;
    return &value.at(std::string(key));
}

std::string required_string(const Json& value, std::string_view key) {
    const Json* item = field(value, key);
    if (item == nullptr || !item->is_string()) {
        invalid_plan(std::string("action requires string field '") + std::string(key) + "'");
    }
    return item->get<std::string>();
}

Path resolve_path(const Path& directory, const std::string& value, std::string_view what) {
    if (value.empty()) invalid_plan(std::string(what) + " path is empty");
    Path p = cx::path(value);
    if (p.is_relative()) p = directory / p;
    return p.lexically_normal();
}

bool is_source_extension(std::string extension) {
    std::transform(extension.begin(), extension.end(), extension.begin(),
                   [](unsigned char c) { return static_cast<char>(c >= 'A' && c <= 'Z' ? c + ('a' - 'A') : c); });
    return extension == ".c" || extension == ".cc" || extension == ".cpp" ||
           extension == ".cxx" || extension == ".c++" || extension == ".m" ||
           extension == ".mm";
}

std::vector<std::string> action_arguments(const Json& action) {
    const Json* args = field(action, "arguments");
    if (args == nullptr || !args->is_array()) invalid_plan("action arguments must be an array");

    std::vector<std::string> result;
    result.reserve(args->size());
    for (const Json& arg : *args) {
        if (!arg.is_string()) invalid_plan("every action argument must be a string");
        result.push_back(arg.get<std::string>());
    }

    // Response-file planning may replace arguments with a single @file token.
    // Prefer the retained original argument vector so consumers need not parse
    // an implementation-specific response file.
    if (result.size() == 1 && result.front().size() > 1 && result.front().front() == '@') {
        const Json* metadata = field(action, "metadata");
        const Json* original = metadata == nullptr ? nullptr : field(*metadata, "originalArguments");
        if (original != nullptr) {
            if (!original->is_array()) invalid_plan("metadata.originalArguments must be an array");
            result.clear();
            result.reserve(original->size());
            for (const Json& arg : *original) {
                if (!arg.is_string()) invalid_plan("metadata.originalArguments must contain only strings");
                result.push_back(arg.get<std::string>());
            }
        }
    }
    return import_response_arguments(result, cx::path(required_string(action, "directory"))).at("arguments").get<std::vector<std::string>>();
}

std::vector<std::string> source_inputs(const Json& action) {
    const Json* metadata = field(action, "metadata");
    const Json* explicit_source = metadata == nullptr ? nullptr : field(*metadata, "source");
    if (explicit_source != nullptr) {
        if (!explicit_source->is_string()) invalid_plan("metadata.source must be a string");
        return {explicit_source->get<std::string>()};
    }

    const Json* inputs = field(action, "inputs");
    if (inputs == nullptr || !inputs->is_array()) invalid_plan("action inputs must be an array");
    if (inputs->size() > max_inputs_per_action) invalid_plan("action input count exceeds bound");
    std::vector<std::string> sources;
    for (const Json& input : *inputs) {
        if (!input.is_string()) invalid_plan("action inputs must contain only strings");
        const std::string name = input.get<std::string>();
        if (is_source_extension(cx::path(name).extension().string())) sources.push_back(name);
    }
    return sources;
}

std::vector<std::string> include_arguments(const Json& plan, const std::vector<std::string>& args) {
    std::vector<std::string> result = args;
    const Json* toolchain = field(plan, "toolchain");
    const Json* directories = toolchain == nullptr ? nullptr : field(*toolchain, "includeDirectories");
    if (directories == nullptr) return result;
    if (!directories->is_array()) invalid_plan("toolchain.includeDirectories must be an array");

    // Detect both joined and split MSVC include options. Only descriptor-provided
    // directories are considered; no SDK or environment probing is performed.
    std::set<std::string> already;
    for (std::size_t i = 0; i < result.size(); ++i) {
        const std::string& a = result[i];
        if (a.size() > 2 && (a[0] == '/' || a[0] == '-') &&
            (a[1] == 'I' || a[1] == 'i')) {
            already.insert(a.substr(2));
        } else if ((a == "/I" || a == "-I") && i + 1 < result.size()) {
            already.insert(result[i + 1]);
        }
    }
    for (const Json& dir : *directories) {
        if (!dir.is_string()) invalid_plan("toolchain.includeDirectories must contain strings");
        const std::string value = dir.get<std::string>();
        if (value.empty()) continue;
        if (already.insert(value).second) result.push_back("/I" + value);
    }
    return result;
}

} // namespace

Json compilation_database(const Json& plan) {
    if (plan.value("deferredCpp2",false))
        fail("msvc_compdb_deferred","Cpp2 translation and CXC Strict must complete before exporting generated-C++ compiler commands");
    const Json* actions_value = field(plan, "actions");
    if (actions_value == nullptr || !actions_value->is_array()) invalid_plan("plan.actions must be an array");
    if (actions_value->size() > max_actions) invalid_plan("action count exceeds bound");

    Json commands = Json::array();
    Json limitations = Json::array();
    std::set<std::string> seen;
    std::size_t total_inputs = 0;

    for (const Json& action : *actions_value) {
        if (!action.is_object()) invalid_plan("each action must be an object");
        const std::string kind = required_string(action, "kind");
        if (kind != "compile" && kind != "syntax-check") continue;

        const std::string directory_text = required_string(action, "directory");
        const Path directory = cx::path(directory_text).lexically_normal();
        const std::vector<std::string> sources = source_inputs(action);
        total_inputs += sources.size();
        if (total_inputs > max_total_inputs) invalid_plan("total source input count exceeds bound");
        if (sources.empty()) continue;

        std::vector<std::string> args = include_arguments(plan, action_arguments(action));
        const auto program = required_string(action, "program");
        if (args.empty() || args.front() != program) args.insert(args.begin(), program);
        const Json* output_value = field(action, "outputs");
        std::string output;
        if (output_value != nullptr) {
            if (!output_value->is_array()) invalid_plan("action outputs must be an array");
            for (const Json& candidate : *output_value) {
                if (!candidate.is_string()) invalid_plan("action outputs must contain only strings");
                output = candidate.get<std::string>();
                if (!output.empty()) break;
            }
        }

        for (const std::string& source : sources) {
            const Path file = resolve_path(directory, source, "source");
            Json command = Json::object();
            command["directory"] = cx::u8(directory);
            command["file"] = cx::u8(file);
            command["arguments"] = args;
            const auto metadata=action.value("metadata",Json::object());
            if (metadata.contains("cpp2Translation")) {
                const auto& translation=metadata.at("cpp2Translation");
                command["cx"]={{"language","cpp2"},{"source",translation.at("source")},
                    {"generatedSource",translation.at("generatedSource")},
                    {"sourceMapFormat",translation.at("sourceMapFormat")}};
            }
            if (!output.empty()) command["output"] = cx::u8(resolve_path(directory, output, "output"));
            const std::string key = cx::u8(directory) + "\n" + cx::u8(file) + "\n" + (output.empty() ? std::string() : cx::u8(resolve_path(directory, output, "output")));
            if (seen.insert(key).second) commands.push_back(std::move(command));
        }
    }

    return Json{{"format", "cx-msvc-compilation-database/1"},
                {"commands", std::move(commands)},
                {"limitations", std::move(limitations)}};
}

} // namespace cx::msvc
