// SPDX-License-Identifier: Apache-2.0
#pragma once

#include "capnp_schema_layout.hpp"
#include <expected>
#include <string>
#include <string_view>
#include <variant>
#include <vector>

namespace cx::model::capnp::schema {

enum class ConstantErrorCode {
    syntax, limit, duplicate_name, schema, unknown_type, unsupported_type, invalid_value
};

struct ConstantError {
    ConstantErrorCode code;
    Location location;
    std::string message;
};

template<class T> using ConstantResult = std::expected<T, ConstantError>;

struct ConstantDeclaration {
    std::string name;
    Type type;
    std::string source_value;
    Location location;
    Location value_location;
};

// The existing parser receives the source with constant declarations replaced
// by whitespace. Locations in schema and constants refer to the original input.
struct ConstantDocument {
    Document schema;
    std::vector<ConstantDeclaration> constants;
};

struct ConstantOptions {
    ParseLimits parse_limits{};
    std::size_t max_constants=4096;
    std::size_t max_value_depth=64;
};

// Extracts top-level constants, ignoring #, // and /* */ comments just like
// the schema parser. Nested constants remain the responsibility of
// the underlying schema parser. Values are retained as source expressions.
ConstantResult<ConstantDocument> parse_constants(
    std::string_view source, ConstantOptions options={});

// bits uses the wire representation for scalars and the ordinal for enums.
// The kind distinguishes signed, unsigned and floating-point representations.
struct ResolvedConstant {
    WireType kind=WireType::void_;
    std::uint64_t bits=0;
    std::string enum_name;
};

// Resolves local scalar and enum constants using the supplied schema layout.
// Dotted enum references accept normal IDL whitespace and comments.
// Pointer constants and imported types are deliberately unsupported.
ConstantResult<ResolvedConstant> resolve_constant(
    const ConstantDeclaration& constant, const LayoutDocument& layout);

} // namespace cx::model::capnp::schema
