// SPDX-License-Identifier: Apache-2.0
#include "capnp_schema_declaration_query.hpp"

#include <string_view>
#include <utility>
#include <variant>

namespace cx::model::capnp::schema {
namespace {

struct Match {
    const Declaration* declaration;
    std::vector<std::string> path;
};

std::string join_path(std::span<const std::string> path) {
    std::string result;
    for (std::size_t i = 0; i < path.size(); ++i) {
        if (i > 0) result.push_back('.');
        result.append(path[i]);
    }
    return result;
}

void collect_matches(const std::vector<Declaration>& declarations,
                     const DeclarationIdentity& identity,
                     std::vector<std::string>& path,
                     std::vector<Match>& matches) {
    for (const auto& declaration : declarations) {
        path.push_back(declaration.name);
        bool matches_identity = false;
        if (const auto* id = std::get_if<std::uint64_t>(&identity)) {
            matches_identity = declaration.id && *declaration.id == *id;
        } else {
            matches_identity = path == std::get<std::vector<std::string>>(identity);
        }
        if (matches_identity) matches.push_back({&declaration, path});
        collect_matches(declaration.nested, identity, path, matches);
        path.pop_back();
    }
}

std::expected<std::vector<interface_index::Entry>, LookupError> find_interface_methods(
    std::span<const std::string> path,
    std::span<const interface_index::Index> interface_indices) {
    if (interface_indices.empty()) return std::vector<interface_index::Entry>{};

    const std::string qualified_name = join_path(path);
    const interface_index::Index* matched = nullptr;
    for (const auto& index : interface_indices) {
        if (index.root_name() != qualified_name) continue;
        if (matched) return std::unexpected(LookupError::ambiguous_declaration);
        matched = &index;
    }
    if (!matched) return std::vector<interface_index::Entry>{};

    const auto methods = matched->methods();
    return std::vector<interface_index::Entry>(methods.begin(), methods.end());
}

} // namespace

std::expected<DeclarationDescription, LookupError> query_declaration(
    const Document& document,
    const DeclarationIdentity& declaration,
    std::span<const interface_index::Index> interface_indices) {
    std::vector<Match> matches;
    std::vector<std::string> path;
    collect_matches(document.declarations, declaration, path, matches);
    if (matches.empty()) return std::unexpected(LookupError::unknown_declaration);
    if (matches.size() != 1) return std::unexpected(LookupError::ambiguous_declaration);

    const auto& match = matches.front();
    auto methods = find_interface_methods(match.path,
        match.declaration->kind == Kind::interface_type ? interface_indices : std::span<const interface_index::Index>{});
    if (!methods) return std::unexpected(methods.error());

    std::vector<ChildDeclaration> children;
    children.reserve(match.declaration->nested.size());
    for (const auto& nested : match.declaration->nested) {
        std::vector<std::string> child_path = match.path;
        child_path.push_back(nested.name);
        auto child_methods = find_interface_methods(child_path,
            nested.kind == Kind::interface_type ? interface_indices : std::span<const interface_index::Index>{});
        if (!child_methods) return std::unexpected(child_methods.error());
        children.push_back(ChildDeclaration{
            .kind = nested.kind,
            .name = nested.name,
            .path = std::move(child_path),
            .id = nested.id,
            .location = nested.location,
            .interface_methods = std::move(*child_methods),
            .interface_extends = nested.interface_extends,
            .declared_interface_methods = nested.interface_methods,
            .generic_parameters = nested.generic_parameters,
            .annotations = nested.annotations,
        });
    }

    return DeclarationDescription{
        .kind = match.declaration->kind,
        .name = match.declaration->name,
        .declaration_path = match.path,
        .declaration_id = match.declaration->id,
        .location = match.declaration->location,
        .fields = match.declaration->fields,
        .enumerators = match.declaration->enumerators,
        .annotations = match.declaration->annotations,
        .generic_parameters = match.declaration->generic_parameters,
        .children = std::move(children),
        .interface_methods = std::move(*methods),
        .interface_extends = match.declaration->interface_extends,
        .declared_interface_methods = match.declaration->interface_methods,
    };
}

std::expected<AnnotationDeclaration, LookupError> query_annotation_declaration(
    const Document& document, const AnnotationIdentity& identity) {
    const AnnotationDeclaration* found = nullptr;
    for (const auto& annotation : document.annotation_declarations) {
        bool match = false;
        if (const auto* id = std::get_if<std::uint64_t>(&identity))
            match = annotation.id == *id;
        else
            match = annotation.name == std::get<std::string>(identity);
        if (!match) continue;
        if (found) return std::unexpected(LookupError::ambiguous_declaration);
        found = &annotation;
    }
    if (!found) return std::unexpected(LookupError::unknown_declaration);
    return *found;
}

std::vector<AnnotationOccurrence> query_annotation_applications(
    const Document& document, std::string_view name) {
    std::vector<AnnotationOccurrence> result;
    std::vector<std::string> path;
    auto collect = [&](const auto& apps, AnnotationTarget target,
                       std::optional<std::string> member_name = {},
                       std::optional<std::uint16_t> ordinal = {}) {
        for (const auto& app : apps)
            if (app.name == name)
                result.push_back({target,path,member_name,ordinal,app});
    };
    collect(document.annotations, AnnotationTarget::file);
    auto visit = [&](auto&& self, const Declaration& declaration) -> void {
        path.push_back(declaration.name);
        const auto target = declaration.kind == Kind::structure ? AnnotationTarget::structure :
            declaration.kind == Kind::enumeration ? AnnotationTarget::enumeration : AnnotationTarget::interface_type;
        collect(declaration.annotations, target);
        for (const auto& field : declaration.fields)
            collect(field.annotations, AnnotationTarget::field, field.name, field.ordinal);
        for (const auto& member : declaration.enumerators)
            collect(member.annotations, AnnotationTarget::enumerator, member.name, member.ordinal);
        for (const auto& child : declaration.nested) self(self, child);
        path.pop_back();
    };
    for (const auto& declaration : document.declarations) visit(visit, declaration);
    return result;
}

std::expected<Import, LookupError> query_import_declaration(
    const Document& document, std::string_view alias) {
    const Import* found = nullptr;
    for (const auto& import : document.imports) {
        if (import.alias != alias) continue;
        if (found) return std::unexpected(LookupError::ambiguous_declaration);
        found = &import;
    }
    if (!found) return std::unexpected(LookupError::unknown_declaration);
    return *found;
}

} // namespace cx::model::capnp::schema
