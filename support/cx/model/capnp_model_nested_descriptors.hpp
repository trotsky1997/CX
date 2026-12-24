// SPDX-License-Identifier: Apache-2.0
#pragma once

#include "capnp_descriptor_schema_emit.hpp"
#include "capnp_schema_layout.hpp"

#include <cstdint>
#include <expected>
#include <string>
#include <string_view>
#include <vector>

namespace cx::model::capnp::schema {

// A field owns its spelling and its complete native wire type. Ordinals are
// supplied by the caller and are preserved through schema generation.
struct NestedDescriptorField {
    std::string name;
    std::uint16_t ordinal = 0;
    Type type;
    std::optional<std::string> default_expression;
};

struct NestedDescriptorModel {
    std::string name;
    std::vector<NestedDescriptorField> fields;
};

struct NestedDescriptorError {
    std::vector<Error> errors;
};

// Returns the actual AST consumed by layout_document, bound code generation and
// dynamic input/encoding. file_name is diagnostic provenance, not a file write.
std::expected<Document,NestedDescriptorError>
describe_nested_descriptor_schema(std::string_view file_name,std::uint64_t file_id,
                                  const std::vector<NestedDescriptorModel>& models);

// Builds one local Cap'n Proto file containing all named structures. A named
// type must refer to a structure in this bundle; primitive and List types are
// represented with Type arguments directly.
std::expected<std::string, NestedDescriptorError>
emit_nested_descriptor_schema(std::string_view file_name,
                              std::uint64_t file_id,
                              const std::vector<NestedDescriptorModel>& models);

} // namespace cx::model::capnp::schema
