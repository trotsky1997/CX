// SPDX-License-Identifier: Apache-2.0
#pragma once

#include "capnp_schema.hpp"
#include <expected>
#include <string>
#include <string_view>
#include <variant>
#include <vector>

namespace cx::model::capnp::schema {

// A path contains exact declaration names from the document root inward.
// IDs refer to explicit declaration IDs present in the parsed document.
using DeclarationIdentity = std::variant<std::uint64_t, std::vector<std::string>>;
using FieldIdentity = std::variant<std::uint16_t, std::string>;

enum class LookupError { unknown_declaration, ambiguous_declaration,
                         unknown_field, ambiguous_field, not_a_structure };

// Owns its data and remains valid after the source document is destroyed.
struct FieldDescription {
    std::vector<std::string> declaration_path;
    std::optional<std::uint64_t> declaration_id;
    Field field;
    Location declaration_location;
    std::vector<AnnotationApplication> declaration_annotations;
    std::vector<std::string> generic_parameters;
};

std::expected<FieldDescription, LookupError> lookup_field(
    const Document& document, const DeclarationIdentity& declaration,
    const FieldIdentity& field);

} // namespace cx::model::capnp::schema
