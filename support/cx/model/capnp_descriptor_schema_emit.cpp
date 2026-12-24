// SPDX-License-Identifier: Apache-2.0
#include "capnp_descriptor_schema_emit.hpp"

#include <utility>

namespace cx::model::capnp::schema {
namespace {

bool valid_type_name(std::string_view name) {
    if (name.empty()) return false;
    const auto first = static_cast<unsigned char>(name.front());
    if (!((first >= 'A' && first <= 'Z') || (first >= 'a' && first <= 'z') || first == '_'))
        return false;
    for (unsigned char c : name)
        if (!((c >= 'A' && c <= 'Z') || (c >= 'a' && c <= 'z') ||
              (c >= '0' && c <= '9') || c == '_')) return false;
    return true;
}

} // namespace

std::expected<std::string, DescriptorError>
emit_descriptor_schema(std::string_view structure_name,
                       std::uint64_t file_id,
                       const std::vector<DescriptorField>& fields) {
    Document document;
    document.file_id = file_id;
    Declaration declaration;
    declaration.kind = Kind::structure;
    declaration.name = std::string(structure_name);

    DescriptorError failures;
    if (fields.empty()) {
        declaration.fields.clear();
    }

    for (std::size_t index = 0; index < fields.size(); ++index) {
        const auto& supplied = fields[index];
        const Location location{index, 1, index + 1};
        if (supplied.declared_wire_type.empty()) {
            failures.errors.push_back({location, "declared wire type must not be empty"});
            continue;
        }
        if (supplied.type_alias && !valid_type_name(*supplied.type_alias)) {
            failures.errors.push_back({location, "type alias must be a Cap'n Proto type identifier"});
            continue;
        }

        Field field;
        field.name = supplied.name;
        field.ordinal = supplied.ordinal;
        field.type.name = supplied.type_alias.value_or(supplied.declared_wire_type);
        field.type.arguments = supplied.nested_type;
        field.default_expression = supplied.default_expression;
        field.location = location;
        declaration.fields.push_back(std::move(field));
    }

    if (!failures.errors.empty()) return std::unexpected(std::move(failures));
    document.declarations.push_back(std::move(declaration));

    auto emitted = emit(document);
    if (!emitted) {
        failures.errors.push_back(emitted.error());
        return std::unexpected(std::move(failures));
    }
    return std::move(*emitted);
}

} // namespace cx::model::capnp::schema
