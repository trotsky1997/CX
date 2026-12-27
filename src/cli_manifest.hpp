// SPDX-License-Identifier: Apache-2.0
#pragma once
#include "arguments.hpp"
#include "cli_manifest_material.hpp"
#include "cli_directory.hpp"
#include "cli_manifest_path.hpp"

namespace cx::cli {
inline Json field_manifest(const Field &field) {
    Strings names;
    if (!field.alias.empty()) names.push_back(field.alias);
    names.push_back(field.name);
    Strings conflicts, prerequisites;
    for (auto constraint : field.conflicts) conflicts.push_back(constraint->name);
    for (auto constraint : field.prerequisites) prerequisites.push_back(constraint->name);
    Json validation;
    using Check = Field::Check;
    switch (field.rule) {
    case Check::any: validation = {{"kind", "any"}}; break;
    case Check::choices: validation = {{"kind", "choices"}, {"choices",field.allowed}}; break;
    case Check::range: validation = {{"kind", "range"}, {"min",field.low}, {"max",field.high}}; break;
    case Check::positive: validation = {{"kind", "positive"}}; break;
    case Check::nonnegative: validation = {{"kind", "nonnegative"}}; break;
    }
    return {{"name",field.name},{"names",names},{"description",field.description},
            {"type",field.type()},{"scope",field.name == "--help" || field.name == "--json"
                    ? "output" : "command"},
            {"positional",field.positional()},{"required",field.mandatory},{"arity",field.arity},
            {"repeated",field.repeated},{"variadic",field.variadic},
            {"separator",field.separator ? Json(string(1,field.separator)) : Json(nullptr)},
            {"validation",validation},{"conflicts",conflicts},{"requires",prerequisites}};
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
        const auto category = path.size() > 1 ? path.front() : string("root");
        commands.push_back({{"path",path},{"category",category},{"description",command.description},
                            {"output",{{"dedicatedStream",protocol(command.name)},
                                       {"json",!protocol(command.name)},{"jsonLines",watch}}},
                            {"options",options}});
    }
    return {{"format","cx-cli/2"},{"schema",2},{"version",cli_manifest_version_text(version)},{"globalOptions",Json::array({directory_manifest(),manifest_path_manifest()})},{"commands",commands},{"work",{{"registeredCommands",catalog.commands.size()},{"declaredFields",fields},{"returnedCommands",commands.size()}}}};
}
} // namespace cx::cli
