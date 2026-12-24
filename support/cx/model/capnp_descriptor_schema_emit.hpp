// SPDX-License-Identifier: Apache-2.0
#pragma once

#include "capnp_schema_emit.hpp"

#include <cstdint>
#include <expected>
#include <optional>
#include <string>
#include <string_view>
#include <vector>

namespace cx::model::capnp::schema {

// An explicit field description for schema generation. This API consumes the
// supplied descriptor data; it does not inspect C++ objects or claim reflection.
struct DescriptorField {
    std::string name;
    std::uint16_t ordinal = 0;
    // A Cap'n Proto wire type spelling, such as "UInt32", "Text", or "List".
    // For parameterized types use nested_type, which preserves the native Type
    // representation instead of parsing a second type grammar here.
    std::string declared_wire_type;
    std::optional<std::string> default_expression;
    // Optional source-level alias spelling for the field's type. When supplied,
    // it is used as the emitted type name and nested_type supplies its arguments.
    std::optional<std::string> type_alias;
    std::vector<Type> nested_type;
};

struct DescriptorError {
    std::vector<Error> errors;
};

// Builds a native schema Document from explicit descriptors and delegates IDL
// formatting and canonical validation to the schema emitter.
std::expected<std::string, DescriptorError>
emit_descriptor_schema(std::string_view structure_name,
                       std::uint64_t file_id,
                       const std::vector<DescriptorField>& fields);

} // namespace cx::model::capnp::schema
