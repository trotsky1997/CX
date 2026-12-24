// SPDX-License-Identifier: Apache-2.0
#include "msvc_pch_configuration.hpp"

#include <algorithm>
#include <set>
#include <string>

namespace cx::msvc {
namespace {

bool string_field(const Json& object, const char* key) {
    return object.is_object() && object.contains(key) && object[key].is_string() &&
           !object[key].get<std::string>().empty();
}

std::string runtime_name(std::string value) {
    if (!value.empty() && (value[0] == '/' || value[0] == '-')) value.erase(0, 1);
    return value;
}

bool valid_runtime(const std::string& value) {
    return value == "MD" || value == "MDd" || value == "MT" || value == "MTd";
}

Path resolve_path(const Path& directory, const std::string& value) {
    Path result = path(value);
    if (result.is_relative()) result = directory / result;
    return result.lexically_normal();
}

// Encode each byte so user-supplied identifiers cannot introduce path traversal
// or collide through case folding on Windows.
std::string component(const std::string& value) {
    static constexpr char digits[] = "0123456789abcdef";
    std::string encoded = "x";
    for (unsigned char ch : value) {
        encoded += digits[ch >> 4];
        encoded += digits[ch & 15];
    }
    return encoded;
}

bool marked(const Json& unit, const char* key) {
    if (!unit.contains(key)) return false;
    const auto& value = unit[key];
    return !value.is_null() && value != false && value != "";
}

bool separate_unit(const Json& unit) {
    if (marked(unit, "module") || marked(unit, "headerUnit")) return true;
    if (!string_field(unit, "kind")) return false;
    const auto kind = unit["kind"].get<std::string>();
    return kind == "module" || kind == "module-interface" || kind == "module-implementation" ||
           kind == "header-unit" || kind == "headerUnit";
}

bool syntax_only(const Json& unit) {
    return (unit.contains("syntaxOnly") && unit["syntaxOnly"] == true) ||
           (unit.contains("syntax_only") && unit["syntax_only"] == true);
}

} // namespace

Json plan_pch_configuration(const Path& directory, const Json& request, const Json& units) {
    Json errors = Json::array();
    Json result{{"ok", false}, {"units", units}, {"groups", Json::array()}, {"errors", errors}};
    auto error = [&](const std::string& code, const std::string& message,
                     const std::string& source, const std::string& field) {
        errors.push_back(Json{{"code", code}, {"message", message}, {"source", source}, {"field", field}});
    };
    for (const char* key : {"target", "architecture", "configuration", "runtime", "header", "creator", "outputDirectory"}) {
        if (!string_field(request, key)) error("invalid_request", "Expected a non-empty string", "", key);
    }
    if (!units.is_array()) error("invalid_units", "Expected an array of compilation units", "", "units");
    if (request.is_object() && request.contains("forceInclude") && !request["forceInclude"].is_boolean())
        error("invalid_request", "Expected a boolean", "", "forceInclude");
    if (!errors.empty()) { result["errors"] = errors; return result; }

    const auto runtime = runtime_name(request["runtime"].get<std::string>());
    if (!valid_runtime(runtime)) error("invalid_runtime", "Expected MD, MDd, MT or MTd", "", "runtime");
    const auto creator = u8(resolve_path(directory, request["creator"].get<std::string>()));
    const auto header = request["header"].get<std::string>();
    Path output = resolve_path(directory, request["outputDirectory"].get<std::string>());
    for (const char* key : {"target", "architecture", "configuration"})
        output /= component(request[key].get<std::string>());
    output /= component(runtime);
    output /= "configuration.pch";
    const auto output_name = u8(output);
    const bool force = !request.contains("forceInclude") || request["forceInclude"].get<bool>();
    std::set<std::string> seen;
    std::vector<std::size_t> participants;
    Json creator_flags;
    bool found_creator = false;

    for (std::size_t i = 0; i < units.size(); ++i) {
        const auto& unit = units[i];
        if (!string_field(unit, "source")) {
            error("invalid_unit", "Expected a source path", "", "source");
            continue;
        }
        const auto source = u8(resolve_path(directory, unit["source"].get<std::string>()));
        if (!seen.insert(source).second) {
            error("duplicate_source", "Source occurs more than once", source, "source");
            continue;
        }
        const bool is_creator = source == creator;
        if (is_creator) found_creator = true;
        const bool cpp = string_field(unit, "language") && unit["language"] == "c++";
        if (separate_unit(unit) || !cpp) {
            if (is_creator) error("incompatible_creator", "PCH creator must be an ordinary C++ unit", source, "language");
            continue;
        }
        if (syntax_only(unit)) error("incompatible_flags", "PCH cannot be used for syntax-only compilation", source, "syntaxOnly");
        if (unit.contains("pch")) error("existing_pch", "Unit already has a PCH request", source, "pch");
        if (!unit.contains("flags") || !unit["flags"].is_array()) {
            error("invalid_flags", "Effective compiler flags must be an array", source, "flags");
            continue;
        }
        const auto& flags = unit["flags"];
        bool has_runtime = false;
        for (const auto& flag : flags) {
            if (!flag.is_string()) { error("invalid_flags", "Compiler flags must be strings", source, "flags"); continue; }
            auto arg = flag.get<std::string>();
            if (arg.empty() || (arg[0] != '/' && arg[0] != '-')) continue;
            const auto option = arg.substr(1);
            if (valid_runtime(option)) {
                has_runtime = true;
                if (option != runtime) error("incompatible_flags", "Runtime flag differs from the requested runtime", source, "flags");
            }
            if (option == "Zs" || option.rfind("Yc", 0) == 0 || option.rfind("Yu", 0) == 0 ||
                option.rfind("Fp", 0) == 0 || option.rfind("interface", 0) == 0 ||
                option.rfind("exportHeader", 0) == 0 || option.rfind("headerUnit", 0) == 0 ||
                option.rfind("internalPartition", 0) == 0 || option.rfind("ifc", 0) == 0)
                error("incompatible_flags", "Explicit PCH, syntax-only or module options cannot be combined with this plan", source, "flags");
        }
        if (!has_runtime) error("missing_runtime", "Effective flags must include the selected runtime switch", source, "flags");
        if (is_creator) creator_flags = flags;
        participants.push_back(i);
    }
    if (!found_creator) error("missing_creator", "Creator source is not present in units", creator, "creator");
    if (found_creator && creator_flags.is_array()) {
        for (auto i : participants) {
            const auto& unit = units[i];
            if (unit["flags"] != creator_flags)
                error("incompatible_flags", "Effective compiler flags differ from the PCH creator", u8(resolve_path(directory, unit["source"].get<std::string>())), "flags");
        }
    }
    if (!errors.empty()) { result["errors"] = errors; return result; }
    if (!creator_flags.is_array()) {
        error("missing_creator", "Creator has no usable compiler flags", creator, "creator");
        result["errors"] = errors;
        return result;
    }

    Json planned = units;
    Json consumers = Json::array();
    for (auto i : participants) {
        auto& unit = planned[i];
        const auto source = u8(resolve_path(directory, unit["source"].get<std::string>()));
        const bool create = source == creator;
        unit["pch"] = Json{{"mode", create ? "create" : "use"}, {"header", header},
                           {"output", output_name}, {"forceInclude", force}};
        if (!create) consumers.push_back(source);
    }
    Json group{{"target", request["target"]}, {"architecture", request["architecture"]},
               {"configuration", request["configuration"]}, {"runtime", runtime},
               {"creator", creator}, {"output", output_name}, {"consumers", consumers}};
    result["ok"] = true;
    result["units"] = planned;
    result["groups"].push_back(group);
    return result;
}

// Integration in project_input: after expanding each configuration's complete
// compile flags and before compile_action/manifest_stages, call
// plan_pch_configuration(output_base, pch_request, units). Supply the selected
// runtime switch in each unit's flags and the same absolute output_base used for
// other build artifacts. On !ok propagate errors and stop that configuration.
// Replace units with result["units"] on success. compile_action must pass each
// unit to append_pch_arguments, preserving its output/dependency records. Connect
// each group output to its creator action and schedule consumers after that
// action. Keep module/header-unit actions on their existing separate path.

} // namespace cx::msvc
