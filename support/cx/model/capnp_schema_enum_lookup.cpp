// SPDX-License-Identifier: Apache-2.0
#include "capnp_schema_enum_lookup.hpp"

#include "capnp_schema_declaration_query.hpp"

#include <cstddef>
#include <span>
#include <utility>
#include <variant>

namespace cx::model::capnp::schema {
namespace {

EnumLookupError map_declaration_error(LookupError error) noexcept {
    switch (error) {
    case LookupError::unknown_declaration:
        return EnumLookupError::unknown_declaration;
    case LookupError::ambiguous_declaration:
        return EnumLookupError::ambiguous_declaration;
    case LookupError::not_a_structure:
    case LookupError::unknown_field:
    case LookupError::ambiguous_field:
        return EnumLookupError::unknown_declaration;
    }
    return EnumLookupError::unknown_declaration;
}

bool matches_enumerator(const Enumerator& candidate, const EnumeratorIdentity& target) noexcept {
    return std::visit(
        [&candidate](const auto& key) noexcept -> bool {
            using KeyType = std::decay_t<decltype(key)>;
            if constexpr (std::is_same_v<KeyType, std::uint16_t>) {
                return candidate.ordinal == key;
            } else {
                return candidate.name == key;
            }
        },
        target);
}

std::expected<std::size_t, EnumLookupError> find_unique_enumerator(
    std::span<const Enumerator> enumerators,
    const EnumeratorIdentity& target) noexcept {
    std::optional<std::size_t> matched_index;
    for (std::size_t i = 0; i < enumerators.size(); ++i) {
        if (!matches_enumerator(enumerators[i], target)) {
            continue;
        }
        if (matched_index.has_value()) {
            return std::unexpected(EnumLookupError::ambiguous_enumerator);
        }
        matched_index = i;
    }
    if (!matched_index.has_value()) {
        return std::unexpected(EnumLookupError::unknown_enumerator);
    }
    return *matched_index;
}

} // namespace

std::expected<EnumDescription, EnumLookupError> lookup_enum(
    const Document& document,
    const DeclarationIdentity& declaration) {
    auto queried = query_declaration(document, declaration);
    if (!queried.has_value()) {
        return std::unexpected(map_declaration_error(queried.error()));
    }
    if (queried->kind != Kind::enumeration) {
        return std::unexpected(EnumLookupError::not_an_enumeration);
    }

    return EnumDescription{
        .name = std::move(queried->name),
        .declaration_path = std::move(queried->declaration_path),
        .declaration_id = queried->declaration_id,
        .location = queried->location,
        .enumerators = std::move(queried->enumerators),
        .annotations = std::move(queried->annotations),
    };
}

std::expected<EnumeratorDescription, EnumLookupError> lookup_enumerator(
    const Document& document,
    const DeclarationIdentity& declaration,
    const EnumeratorIdentity& enumerator) {
    auto enum_desc = lookup_enum(document, declaration);
    if (!enum_desc.has_value()) {
        return std::unexpected(enum_desc.error());
    }

    auto matched_index = find_unique_enumerator(enum_desc->enumerators, enumerator);
    if (!matched_index.has_value()) {
        return std::unexpected(matched_index.error());
    }

    return EnumeratorDescription{
        .declaration_path = std::move(enum_desc->declaration_path),
        .declaration_id = enum_desc->declaration_id,
        .declaration_location = enum_desc->location,
        .declaration_annotations = std::move(enum_desc->annotations),
        .enumerator = std::move(enum_desc->enumerators[*matched_index]),
    };
}

} // namespace cx::model::capnp::schema
