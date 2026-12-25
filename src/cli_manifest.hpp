// SPDX-License-Identifier: Apache-2.0
#pragma once
#include "arguments.hpp"
#include "cli_paths.hpp"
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
inline Strings canonical_path(std::string_view legacy) {
    // show already dispatches to info; it is an alias, not a second operation.
    if (legacy == "show") legacy = "info";
    for (const auto &route : paths)
        if (route.legacy == legacy)
            return {string(route.group), string(route.leaf)};
    return {string(legacy)};
}
template <class Protocol>
Json describe_cli_v2(const Catalog &catalog, std::string_view version, Protocol protocol) {
    Json commands = Json::array();
    for (const auto &command : catalog.commands) {
        if (command.name == "show") continue;
        const auto path = canonical_path(command.name);
        Json aliases = Json::array(), options = Json::array();
        if (path != Strings{command.name}) aliases.push_back(Strings{command.name});
        if (command.name == "info" &&
            std::any_of(catalog.commands.begin(), catalog.commands.end(),
                        [](const auto &cmd) { return cmd.name == "show"; }))
            aliases.push_back(Strings{"show"});
        bool watch = command.name == "dev";
        for (const auto &field : command.fields) {
            options.push_back(field_manifest(field));
            if (field.name == "--watch") watch = true;
        }
        const auto category = path.size() > 1 ? path.front() : string("root");
        commands.push_back({{"path",path},{"aliases",aliases},{"category",category},
                            {"legacyHandler",command.name},{"description",command.description},
                            {"output",{{"dedicatedStream",protocol(command.name)},
                                       {"json",!protocol(command.name)},{"jsonLines",watch}}},
                            {"options",options}});
    }
    return {{"format","cx-cli/2"},{"schema",2},{"version",string(version)},{"globalOptions",Json::array({directory_manifest(),manifest_path_manifest()})},{"commands",commands}};
}
} // namespace cx::cli
