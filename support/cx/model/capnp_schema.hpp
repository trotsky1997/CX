// SPDX-License-Identifier: Apache-2.0
#pragma once

#include <cstddef>
#include <cstdint>
#include <expected>
#include <optional>
#include <string>
#include <string_view>
#include <vector>
#include "capnp_interface.hpp"

namespace cx::model::capnp::schema {

struct Location { std::size_t offset=0, line=1, column=1; };
struct Error { Location location; std::string message; };
struct Type { std::string name; std::vector<Type> arguments; };
struct Import { std::string alias, path; Location location; };

enum class Kind { structure, enumeration, interface_type };
enum class AnnotationTarget { file, structure, field, enumeration, enumerator, interface_type };
struct AnnotationApplication {
    std::string name;                    // Source spelling, including qualification.
    std::optional<std::string> expression; // Exact expression text inside parentheses.
    Location location;
};
struct AnnotationDeclaration {
    std::string name;
    std::uint64_t id=0;
    std::vector<AnnotationTarget> targets;
    Type value_type;
    Location location;
};
struct Enumerator {
    std::string name;
    std::uint16_t ordinal=0;
    Location location;
    std::vector<AnnotationApplication> annotations;
};
struct Field {
    std::string name;
    std::uint16_t ordinal=0;
    Type type;
    std::optional<std::string> default_expression;
    bool union_member=false;
    Location location;
    std::vector<AnnotationApplication> annotations;
};
struct Declaration {
    Kind kind=Kind::structure;
    std::string name;
    std::optional<std::uint64_t> id;
    std::vector<Field> fields;
    std::vector<Enumerator> enumerators;
    std::vector<Declaration> nested;
    Location location;
    std::vector<AnnotationApplication> annotations;
    // Source-level struct generic parameters, in declaration order.
    std::vector<std::string> generic_parameters;
    std::vector<std::string> interface_extends;
    std::vector<interface_model::Method> interface_methods;
};
struct Document {
    std::uint64_t file_id=0;
    std::vector<Declaration> declarations;
    std::vector<Import> imports;
    std::vector<AnnotationApplication> annotations; // File annotations.
    std::vector<AnnotationDeclaration> annotation_declarations;
    std::optional<Location> file_id_location; // Source @ token; absent for synthetic documents.
};
struct ParseLimits { std::size_t max_bytes=2*1024*1024, max_tokens=100000, max_depth=64, max_annotations=4096; };

// Supports file IDs/imports, structs, anonymous unions, enums, interface declarations,
// bounded annotation declarations,
// annotation applications, struct generic parameters, and qualified named
// generic type arguments. Values are retained as source expressions; annotation
// semantics and generic wire layout are deliberately not interpreted.
// Annotation target validity is checked when declarations are present;
// unresolved qualified references remain representable.
std::expected<Document,Error> parse(std::string_view source, ParseLimits limits={});

} // namespace cx::model::capnp::schema
