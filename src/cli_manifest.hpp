// SPDX-License-Identifier: Apache-2.0
#pragma once
#include "arguments.hpp"
#include "cli_manifest_material.hpp"
#include "cli_directory.hpp"
#include "cli_manifest_path.hpp"

namespace cx::cli {
inline Json field_manifest(const Field &field) {
    Json names = Json::array();
    if (!field.alias.empty()) names.push_back(Json(field.alias));
    names.push_back(Json(field.name));
    Json conflicts = Json::array(), prerequisites = Json::array();
    for (auto constraint : field.conflicts) conflicts.push_back(Json(constraint->name));
    for (auto constraint : field.prerequisites) prerequisites.push_back(Json(constraint->name));
    Json validation = Json::object();
    using Check = Field::Check;
    switch (field.rule) {
    case Check::any: validation["kind"] = "any"; break;
    case Check::choices:
        validation["kind"] = "choices";
        validation["choices"] = manifest_text_array(field.allowed);
        break;
    case Check::range:
        validation["kind"] = "range";
        validation["min"] = field.low;
        validation["max"] = field.high;
        break;
    case Check::positive: validation["kind"] = "positive"; break;
    case Check::nonnegative: validation["kind"] = "nonnegative"; break;
    }
    Json result = Json::object();
    result["name"] = field.name;
    result["names"] = std::move(names);
    result["description"] = field.description;
    result["type"] = field.type();
    result["scope"] = field.name == "--help" || field.name == "--json" ? "output" : "command";
    result["positional"] = field.positional();
    result["required"] = field.mandatory;
    result["arity"] = field.arity;
    result["repeated"] = field.repeated;
    result["variadic"] = field.variadic;
    result["separator"] = field.separator ? Json(string(1,field.separator)) : Json(nullptr);
    result["validation"] = std::move(validation);
    result["conflicts"] = std::move(conflicts);
    result["requires"] = std::move(prerequisites);
    return result;
}
template <class Protocol>
Json describe_cli_v2(const Catalog &catalog, std::string_view version, Protocol protocol) {
    Json commands = Json::array();
    std::size_t fields=0;
    for (const auto &command : catalog.commands) {
        const auto path = cli_manifest_command_path(command.name);
        Json options = Json::array();
        bool watch = command.name == "dev";
        for (const auto &field : command.fields) {
            options.push_back(field_manifest(field));
            ++fields;
            if (field.name == "--watch") watch = true;
        }
        const bool dedicated = protocol(command.name);
        Json output = Json::object();
        output["dedicatedStream"] = dedicated;
        output["json"] = !dedicated;
        output["jsonLines"] = watch;
        Json item = Json::object();
        item["path"] = manifest_text_array(path);
        item["category"] = path.size() > 1 ? path.front() : string("root");
        item["description"] = command.description;
        item["output"] = std::move(output);
        item["options"] = std::move(options);
        commands.push_back(std::move(item));
    }
    Json globals = Json::array();
    globals.push_back(directory_manifest());
    globals.push_back(manifest_path_manifest());
    Json work = Json::object();
    work["registeredCommands"] = catalog.commands.size();
    work["declaredFields"] = fields;
    work["returnedCommands"] = commands.size();
    Json result = Json::object();
    result["format"] = "cx-cli/2";
    result["schema"] = 2;
    result["version"] = cli_manifest_version_text(version);
    result["globalOptions"] = std::move(globals);
    result["commands"] = std::move(commands);
    result["work"] = std::move(work);
    return result;
}
} // namespace cx::cli
