// SPDX-License-Identifier: Apache-2.0
#pragma once

#include "capnp_schema.hpp"
#include "capnp_schema_field_lookup.hpp"

#include <cstdint>
#include <expected>
#include <optional>
#include <string>
#include <variant>
#include <vector>

namespace cx::model::capnp::schema {

// Identifies an enumerator by exact 16-bit ordinal or exact source name.
using EnumeratorIdentity = std::variant<std::uint16_t, std::string>;

enum class EnumLookupError {
    unknown_declaration,
    ambiguous_declaration,
    not_an_enumeration,
    unknown_enumerator,
    ambiguous_enumerator,
};

// Owns its data and remains valid after the source document is destroyed.
struct EnumDescription {
    std::string name;
    std::vector<std::string> declaration_path;
    std::optional<std::uint64_t> declaration_id;
    Location location;
    std::vector<Enumerator> enumerators;
    std::vector<AnnotationApplication> annotations;
};

// Owns its data and remains valid after the source document is destroyed.
struct EnumeratorDescription {
    std::vector<std::string> declaration_path;
    std::optional<std::uint64_t> declaration_id;
    Location declaration_location;
    std::vector<AnnotationApplication> declaration_annotations;
    Enumerator enumerator;
};

// Looks up an exact enum declaration by full declaration path or explicit
// declaration ID, preserving location and annotation metadata.
[[nodiscard]] std::expected<EnumDescription, EnumLookupError> lookup_enum(
    const Document& document,
    const DeclarationIdentity& declaration);

// Looks up an exact enumerator within an enum declaration by full declaration
// path or explicit declaration ID and enumerator ordinal or name.
[[nodiscard]] std::expected<EnumeratorDescription, EnumLookupError> lookup_enumerator(
    const Document& document,
    const DeclarationIdentity& declaration,
    const EnumeratorIdentity& enumerator);

} // namespace cx::model::capnp::schema
