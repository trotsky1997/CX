// SPDX-License-Identifier: Apache-2.0
#include "msvc_pch.hpp"

#include <stdexcept>
#include <string>

namespace cx::msvc {
namespace {

std::string required_string(const Json& object, const char* key) {
    if (!object.is_object() || !object.contains(key) || !object[key].is_string())
        throw std::invalid_argument(std::string("pch.") + key + " must be a non-empty string");
    auto value = object[key].get<std::string>();
    if (value.empty()) throw std::invalid_argument(std::string("pch.") + key + " must be a non-empty string");
    return value;
}

bool enabled(const Json& unit, const char* key) {
    return unit.contains(key) && unit[key].is_boolean() && unit[key].get<bool>();
}

} // namespace

void append_pch_arguments(const Json& unit, const Path& directory,
                          Strings& arguments, Json& metadata, Json& outputs) {
    if (!unit.is_object() || !unit.contains("pch")) return;
    const auto& pch = unit["pch"];
    if (!pch.is_object()) throw std::invalid_argument("pch must be an object");
    if (!pch.contains("mode") || !pch["mode"].is_string())
        throw std::invalid_argument("pch.mode must be 'create' or 'use'");
    const auto mode = pch["mode"].get<std::string>();
    if (mode != "create" && mode != "use")
        throw std::invalid_argument("pch.mode must be 'create' or 'use'");
    const auto header = required_string(pch, "header");
    const auto output = required_string(pch, "output");

    if (enabled(unit, "syntaxOnly") || enabled(unit, "syntax_only"))
        throw std::invalid_argument("PCH is incompatible with syntax-only compilation");
    if (unit.contains("language") && unit["language"].is_string() &&
        unit["language"].get<std::string>() != "c++")
        throw std::invalid_argument("PCH is only supported for C++ units");
    if (unit.contains("module") && unit["module"] != nullptr && unit["module"] != false &&
        unit["module"] != "" )
        throw std::invalid_argument("PCH is incompatible with module units");

    Path pch_path = path(output);
    if (pch_path.is_relative()) pch_path = directory / pch_path;
    pch_path = pch_path.lexically_normal();
    const auto absolute_pch = pch_path.is_absolute() ? pch_path : Path(std::filesystem::absolute(pch_path));

    arguments.push_back(std::string(mode == "create" ? "/Yc" : "/Yu") + header);
    arguments.push_back(std::string("/Fp") + u8(absolute_pch));
    if (pch.contains("forceInclude")) {
        if (!pch["forceInclude"].is_boolean())
            throw std::invalid_argument("pch.forceInclude must be a boolean");
        if (pch["forceInclude"].get<bool>()) arguments.push_back(std::string("/FI") + header);
    }

    if (!metadata.is_object()) metadata = Json::object();
    metadata["pch"] = Json{{"mode", mode}, {"header", header}, {"path", u8(absolute_pch)}};
    if (!outputs.is_array()) outputs = Json::array();
    outputs.push_back(Json{{"kind", mode == "create" ? "output" : "dependency"},
                           {"path", u8(absolute_pch)}});
}

} // namespace cx::msvc
