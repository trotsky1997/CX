// SPDX-License-Identifier: Apache-2.0
#pragma once

#include "capnp_schema_declaration_query.hpp"

#include <cstdint>
#include <expected>
#include <optional>
#include <span>
#include <string>
#include <variant>
#include <vector>

namespace cx::model::capnp::schema {

using MethodIdentity = std::variant<std::uint16_t, std::string>;

enum class MethodLookupError {
    unknown_declaration,
    ambiguous_declaration,
    missing_interface_index,
    ambiguous_interface_index,
    unknown_method,
    ambiguous_method,
    not_interface
};

// All data is owned, including the method's parameter and result types.
struct MethodDescription {
    std::vector<std::string> interface_path;
    std::optional<std::uint64_t> interface_id;
    std::string declaring_interface;
    interface_index::InterfaceModel::Method method;
    // Source metadata of the requested interface, not necessarily the
    // declaring interface when a resolved inherited method is returned.
    Location interface_location;
    std::vector<AnnotationApplication> interface_annotations;
    std::vector<std::string> generic_parameters;
    std::vector<std::string> interface_extends;
};

// Build the owned inheritance index from declarations in the source document.
// Imported interfaces may be supplied explicitly with their qualified names.
[[nodiscard]] std::expected<interface_index::Index, interface_index::Error> build_interface_index(
    const Document& document, std::string_view root,
    std::span<const interface_model::Interface> imported = {});

// Query a method declared directly in a source interface by name or ordinal.
// No inheritance/index resolution is performed, even if base names are present.
[[nodiscard]] std::expected<MethodDescription, MethodLookupError> lookup_declared_method(
    const Document& document, const DeclarationIdentity& declaration,
    const MethodIdentity& method);

// Resolve the requested interface by exact declaration path or explicit ID.
// The index root must match the declaration's dotted path. An unqualified
// method key must be unique across the entire inheritance graph.
[[nodiscard]] std::expected<MethodDescription, MethodLookupError> lookup_method(
    const Document& document, const DeclarationIdentity& declaration,
    const MethodIdentity& method, std::span<const interface_index::Index> indices);

// Qualify the method key with the exact name of its declaring interface.
[[nodiscard]] std::expected<MethodDescription, MethodLookupError> lookup_method(
    const Document& document, const DeclarationIdentity& declaration,
    const std::string& declaring_interface, const MethodIdentity& method,
    std::span<const interface_index::Index> indices);

} // namespace cx::model::capnp::schema
