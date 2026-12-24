// SPDX-License-Identifier: Apache-2.0
#include "msvc_pe_runtime_selection.hpp"

#include <algorithm>
#include <map>
#include <set>
#include <utility>

namespace cx::msvc {
namespace {

std::string key(std::string value) {
    for (char& c : value) {
        if (c >= 'A' && c <= 'Z') c = static_cast<char>(c - 'A' + 'a');
    }
    return value;
}

void add_diagnostic(Json& diagnostics, const char* code,
                    const std::string& message, const std::string& name) {
    diagnostics.push_back({{"code", code}, {"message", message}, {"import", name}});
}

bool contains_name(const std::vector<std::string>& names, const std::string& wanted) {
    const auto normalized = key(wanted);
    return std::any_of(names.begin(), names.end(), [&](const std::string& name) {
        return key(name) == normalized;
    });
}

} // namespace

PeRuntimeSelection select_pe_runtime_dlls(const PeRuntimeSelectionInput& input) {
    PeRuntimeSelection result;
    result.architecture = input.architecture;
    result.configuration = input.configuration;

    if (input.architecture.empty() || input.configuration.empty()) {
        add_diagnostic(result.diagnostics, "invalid-selection-context",
                       "Architecture and configuration must be explicit", {});
        return result;
    }

    // Index declared ownership by imported DLL name. Components outside the
    // requested target context do not contribute an owner.
    std::map<std::string, std::vector<const PeRuntimeComponent*>> owners;
    for (const auto& component : input.components) {
        if (component.architecture != input.architecture ||
            component.configuration != input.configuration) continue;
        for (const auto& dll : component.imported_dlls) {
            if (!dll.empty()) owners[key(dll)].push_back(&component);
        }
    }

    std::set<std::string> seen_imports;
    std::set<std::string> selected_material;
    for (const auto& imported : input.imports) {
        if (imported.empty()) {
            add_diagnostic(result.diagnostics, "invalid-import",
                           "An imported DLL name is empty", imported);
            continue;
        }
        const auto normalized = key(imported);
        if (!seen_imports.insert(normalized).second) continue;

        if (contains_name(input.system_dlls, imported)) {
            result.system_imports.push_back(imported);
            continue;
        }
        if (contains_name(input.import_library_dlls, imported)) {
            result.import_library_imports.push_back(imported);
            continue;
        }

        const auto found = owners.find(normalized);
        if (found == owners.end() || found->second.empty()) {
            add_diagnostic(result.diagnostics, "unresolved-import",
                           "No declared component owns this imported DLL", imported);
            continue;
        }
        if (found->second.size() != 1) {
            add_diagnostic(result.diagnostics, "ambiguous-import-owner",
                           "More than one declared component owns this imported DLL", imported);
            continue;
        }

        const auto& component = *found->second.front();
        bool material_found = false;
        for (const auto& material : component.runtime_dlls) {
            if (material.dependency != component.dependency || material.source.empty()) continue;
            if (key(cx::u8(material.source.filename())) != normalized) continue;
            material_found = true;
            const auto identity = key(cx::u8(material.source.lexically_normal()));
            if (selected_material.insert(identity).second)
                result.declarations.push_back(material);
        }
        if (!material_found) {
            add_diagnostic(result.diagnostics, "missing-runtime-material",
                           "The owning component declares no matching local runtime DLL", imported);
        }
    }

    result.ok = result.diagnostics.empty();
    return result;
}

} // namespace cx::msvc
