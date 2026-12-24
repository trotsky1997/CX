// SPDX-License-Identifier: Apache-2.0
#include "msvc_dependency_context.hpp"

#include <set>
#include <utility>

namespace cx::msvc {
namespace {

[[noreturn]] void context_error(const string& message) {
    fail("msvc_dependency_context", message);
}

void check_spelling(const string& value, const string& field) {
    if (value.empty() || value.find('\0') != string::npos ||
        value.find_first_of("\r\n") != string::npos)
        context_error(field + " must be a nonempty single-line string");
}

string resolve_path(const string& spelling, const Path& directory) {
    check_spelling(spelling, "path");
    const auto input = path(spelling);
    // A drive-relative or root-relative Windows path cannot be resolved from
    // the working directory alone without additional process state.
    if (!input.is_absolute() && (input.has_root_name() || input.has_root_directory()))
        context_error("partially rooted path is unsupported: " + spelling);
    return u8((input.is_absolute() ? input : directory / input).lexically_normal());
}

std::map<string, string> resolve_bindings(const std::map<string, string>& bindings,
                                         const Path& directory, bool path_keys) {
    std::map<string, string> result;
    for (const auto& [key, value] : bindings) {
        check_spelling(key, "binding key");
        check_spelling(value, "binding value");
        const auto normalized_key = path_keys ? resolve_path(key, directory) : key;
        const auto normalized_value = path_keys ? value : resolve_path(value, directory);
        const auto [it, inserted] = result.emplace(normalized_key, normalized_value);
        if (!inserted && it->second != normalized_value)
            context_error("conflicting bindings for " + normalized_key);
    }
    return result;
}

Json identity_changes(const std::optional<DependencyIdentities>& previous,
                      const DependencyIdentities& current) {
    Json changes = Json::array();
    if (!previous) return changes;
    std::set<string> keys;
    for (const auto& [key, value] : *previous) keys.insert(key);
    for (const auto& [key, value] : current) keys.insert(key);
    for (const auto& key : keys) {
        const auto old = previous->find(key);
        const auto now = current.find(key);
        if (old != previous->end() && now != current.end() && old->second == now->second)
            continue;
        Json before = nullptr;
        Json after = nullptr;
        if (old != previous->end()) before = old->second;
        if (now != current.end()) after = now->second;
        changes.push_back(Json{{"identity", key},
            {"reason", old == previous->end() ? "added" : now == current.end() ? "removed" : "changed"},
            {"previous", before}, {"current", after}});
    }
    return changes;
}

} // namespace

Json dependency_context_report(const Json& document, const DependencyContext& context,
                               const std::optional<DependencyIdentities>& previous_identities) {
    if (context.directory.empty() || !context.directory.is_absolute())
        context_error("compiler working directory must be absolute");
    const auto directory = context.directory.lexically_normal();
    if (context.source.empty()) context_error("translation unit source is required");
    const auto source = resolve_path(u8(context.source), directory);
    const auto modules = resolve_bindings(context.module_ifcs, directory, false);
    const auto headers = resolve_bindings(context.header_ifcs, directory, false);
    const auto generators = resolve_bindings(context.generated_by, directory, true);
    for (const auto& [key, value] : context.identities) {
        check_spelling(key, "identity key");
        check_spelling(value, "identity value");
    }
    if (!context.action.sources.empty()) {
        bool found = false;
        for (const auto& item : context.action.sources)
            if (resolve_path(item, directory) == source) found = true;
        if (!found) context_error("source is not declared by the compiler action: " + source);
    }

    // Normal source_dependencies already owns the parser's normalized records.
    // The raw MSVC/P1689 entry remains supported for explicit API callers.
    const auto parsed = document.value("format",string{})=="cx-msvc-dependency-report/1"
        ? document : parse_dependency_report(document, directory, path(source));
    const Json* selected = nullptr;
    for (const auto& record : parsed.at("records")) {
        if (record.at("source").is_null() || record.at("source") != source) continue;
        if (selected) context_error("multiple dependency records for " + source);
        selected = &record;
    }
    if (!selected) context_error("no dependency record for " + source);

    Json includes = Json::array();
    Json ifcs = Json::array();
    Json generated = Json::array();
    Json unresolved = Json::array();
    std::set<string> generated_paths;
    auto add_generated = [&](const string& file) {
        const auto it = generators.find(file);
        if (it != generators.end() && generated_paths.insert(file).second)
            generated.push_back(Json{{"path", file}, {"generator", it->second}});
    };
    add_generated(source);
    for (const auto& include : selected->at("includes")) {
        includes.push_back(include);
        add_generated(include.get<string>());
    }
    for (const auto* kind : {"requires", "headerUnits"}) {
        const bool header = string(kind) == "headerUnits";
        const auto& bindings = header ? headers : modules;
        for (const auto& requirement : selected->at(kind)) {
            const auto name = requirement.at("name").get<string>();
            const auto bound = bindings.find(name);
            Json bmi = requirement.at("bmi");
            if (bound != bindings.end()) {
                if (!bmi.is_null() && bmi != bound->second)
                    context_error("reported IFC conflicts with declared binding for " + name);
                bmi = bound->second;
            }
            // A reported BMI is evidence of a path, not of a declared binding.
            Json row{{"kind", header ? "header-unit" : "module"}, {"name", name},
                     {"path", bmi}, {"source", requirement.at("source")},
                     {"lookupMethod", requirement.at("lookupMethod")},
                     {"declared", bound != bindings.end()}};
            if (bound == bindings.end()) unresolved.push_back(row);
            if (!bmi.is_null()) add_generated(bmi.get<string>());
            if (!requirement.at("source").is_null())
                add_generated(requirement.at("source").get<string>());
            ifcs.push_back(std::move(row));
        }
    }

    const auto changes = identity_changes(previous_identities, context.identities);
    Json reasons = Json::array();
    if (!previous_identities) reasons.push_back("no_previous_identities");
    else if (!changes.empty()) reasons.push_back("declared_identities_changed");
    Json environment_keys = Json::array();
    for (const auto& [key, value] : context.action.environment) {
        check_spelling(key, "environment key");
        environment_keys.push_back(key);
    }
    return Json{{"format", "cx-msvc-dependency-context/1"},
                {"schema", parsed.at("schema")}, {"directory", u8(directory)},
                {"source", source}, {"primaryOutput", selected->at("primaryOutput")},
                {"headers", std::move(includes)}, {"ifcs", std::move(ifcs)},
                {"generators", std::move(generated)}, {"unresolved", unresolved},
                {"complete", unresolved.empty()}, {"provides", selected->at("provides")},
                {"action", Json{{"toolset", context.action.toolset},
                               {"sdk", context.action.sdk}, {"target", context.action.target},
                               {"configuration", context.action.configuration},
                               {"runtime", context.action.runtime}, {"argv", context.action.argv},
                               {"environmentKeys", std::move(environment_keys)}}},
                {"identities", context.identities}, {"identityChanges", changes},
                {"identityReasons", std::move(reasons)}};
}

} // namespace cx::msvc
