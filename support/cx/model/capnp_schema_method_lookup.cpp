// SPDX-License-Identifier: Apache-2.0
#include "capnp_schema_method_lookup.hpp"

#include <type_traits>
#include <algorithm>

namespace cx::model::capnp::schema {
namespace {

std::string dotted_path(const std::vector<std::string>& path) {
    std::string result;
    bool first = true;
    for (const auto& part : path) {
        if (!first) result += '.';
        result += part;
        first = false;
    }
    return result;
}

bool matches(const interface_model::Method& method, const MethodIdentity& identity) {
    return std::visit([&](const auto& key) {
        using Key = std::decay_t<decltype(key)>;
        if constexpr (std::is_same_v<Key, std::uint16_t>) {
            return method.ordinal == key;
        } else {
            return method.name == key;
        }
    }, identity);
}

std::expected<MethodDescription, MethodLookupError> lookup(
    const Document& document, const DeclarationIdentity& declaration,
    const std::string* declaring_interface, const MethodIdentity& method,
    std::span<const interface_index::Index> indices) {
    auto description = query_declaration(document, declaration);
    if (!description) {
        return std::unexpected(description.error() == LookupError::ambiguous_declaration
            ? MethodLookupError::ambiguous_declaration
            : MethodLookupError::unknown_declaration);
    }

    if (description->kind != Kind::interface_type)
        return std::unexpected(MethodLookupError::not_interface);
    const auto root = dotted_path(description->declaration_path);
    const interface_index::Index* index = nullptr;
    for (const auto& candidate : indices) {
        if (candidate.root_name() != root) continue;
        if (index) return std::unexpected(MethodLookupError::ambiguous_interface_index);
        index = &candidate;
    }
    if (!index) return std::unexpected(MethodLookupError::missing_interface_index);

    const interface_index::Entry* found = nullptr;
    for (const auto& entry : index->methods()) {
        if (declaring_interface && entry.declaring_interface != *declaring_interface) continue;
        if (!matches(entry.method, method)) continue;
        if (found) return std::unexpected(MethodLookupError::ambiguous_method);
        found = &entry;
    }
    if (!found) return std::unexpected(MethodLookupError::unknown_method);
    return MethodDescription{description->declaration_path, description->declaration_id,
                             found->declaring_interface, found->method,
                             description->location, description->annotations,
                             description->generic_parameters, description->interface_extends};
}

} // namespace

std::expected<interface_index::Index, interface_index::Error> build_interface_index(
    const Document& document, std::string_view root,
    std::span<const interface_model::Interface> imported) {
    std::vector<interface_model::Interface> interfaces(imported.begin(), imported.end());
    const auto collect = [&](const auto& self, const std::vector<Declaration>& declarations,
                             const std::string& scope) -> void {
        for (const auto& declaration : declarations) {
            const auto qualified = scope.empty() ? declaration.name : scope + "." + declaration.name;
            if (declaration.kind == Kind::interface_type) {
                const auto& location = declaration.location;
                interfaces.push_back({qualified, declaration.interface_extends,
                                      declaration.interface_methods,
                                      {location.offset, location.line, location.column}});
            }
            self(self, declaration.nested, qualified);
        }
    };
    collect(collect, document.declarations, {});
    const auto contains = [&](std::string_view name) {
        return std::any_of(interfaces.begin(), interfaces.end(), [&](const auto& entry) {
            return entry.name == name;
        });
    };
    for (auto& entry : interfaces) {
        for (auto& base : entry.extends) {
            auto scope = entry.name;
            while (scope.find('.') != std::string::npos) {
                scope.resize(scope.rfind('.'));
                auto candidate = scope + "." + base;
                if (contains(candidate)) { base = std::move(candidate); break; }
            }
        }
    }
    return interface_index::build(root, interfaces);
}

std::expected<MethodDescription, MethodLookupError> lookup_declared_method(
    const Document& document, const DeclarationIdentity& declaration,
    const MethodIdentity& method) {
    auto description = query_declaration(document, declaration);
    if (!description)
        return std::unexpected(description.error() == LookupError::ambiguous_declaration
            ? MethodLookupError::ambiguous_declaration : MethodLookupError::unknown_declaration);
    if (description->kind != Kind::interface_type)
        return std::unexpected(MethodLookupError::not_interface);
    const interface_model::Method* found = nullptr;
    for (const auto& candidate : description->declared_interface_methods) {
        if (!matches(candidate, method)) continue;
        if (found) return std::unexpected(MethodLookupError::ambiguous_method);
        found = &candidate;
    }
    if (!found) return std::unexpected(MethodLookupError::unknown_method);
    return MethodDescription{description->declaration_path, description->declaration_id,
                             dotted_path(description->declaration_path), *found,
                             description->location, description->annotations,
                             description->generic_parameters, description->interface_extends};
}

std::expected<MethodDescription, MethodLookupError> lookup_method(
    const Document& document, const DeclarationIdentity& declaration,
    const MethodIdentity& method, std::span<const interface_index::Index> indices) {
    return lookup(document, declaration, nullptr, method, indices);
}

std::expected<MethodDescription, MethodLookupError> lookup_method(
    const Document& document, const DeclarationIdentity& declaration,
    const std::string& declaring_interface, const MethodIdentity& method,
    std::span<const interface_index::Index> indices) {
    return lookup(document, declaration, &declaring_interface, method, indices);
}

} // namespace cx::model::capnp::schema
