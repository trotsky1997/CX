// SPDX-License-Identifier: Apache-2.0
#include "capnp_schema_field_lookup.hpp"

#include <algorithm>
#include <utility>

namespace cx::model::capnp::schema {
namespace {

struct Match {
    const Declaration* declaration;
    std::vector<std::string> path;
};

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

bool matches_field(const Field& field, const FieldIdentity& identity) {
    if (const auto* ordinal = std::get_if<std::uint16_t>(&identity))
        return field.ordinal == *ordinal;
    return field.name == std::get<std::string>(identity);
}

} // namespace

std::expected<FieldDescription, LookupError> lookup_field(
    const Document& document, const DeclarationIdentity& declaration,
    const FieldIdentity& field) {
    std::vector<Match> matches;
    std::vector<std::string> path;
    collect_matches(document.declarations, declaration, path, matches);
    if (matches.empty()) return std::unexpected(LookupError::unknown_declaration);
    if (matches.size() != 1) return std::unexpected(LookupError::ambiguous_declaration);
    const auto& match = matches.front();
    if (match.declaration->kind != Kind::structure)
        return std::unexpected(LookupError::not_a_structure);

    const Field* found = nullptr;
    for (const auto& candidate : match.declaration->fields) {
        if (!matches_field(candidate, field)) continue;
        if (found) return std::unexpected(LookupError::ambiguous_field);
        found = &candidate;
    }
    if (!found) return std::unexpected(LookupError::unknown_field);
    return FieldDescription{match.path, match.declaration->id, *found,
                            match.declaration->location, match.declaration->annotations,
                            match.declaration->generic_parameters};
}

} // namespace cx::model::capnp::schema
