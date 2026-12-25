// SPDX-License-Identifier: Apache-2.0
#pragma once
#include "capnp_schema.hpp"
#include "capnp.hpp"
#include <cstdint>
#include <expected>
#include <optional>
#include <string>
#include <vector>
namespace cx::model::capnp::schema {
enum class WireType {
    void_, boolean, int8, int16, int32, int64, uint8, uint16, uint32, uint64,
    float32, float64, text, data, list, structure, enumeration
};
struct ResolvedType {
    WireType kind=WireType::void_;
    std::string declaration;
    std::vector<ResolvedType> arguments;
    unsigned data_bits() const noexcept;
    bool is_pointer() const noexcept;
};
struct DefaultValue {
    bool explicit_value=false;
    // Integer two's-complement / IEEE bits, or enum ordinal. Never host ABI offsets.
    std::uint64_t bits=0;
    // Text, arbitrary Data bytes, or the enum source name.
    std::string text;
    std::vector<DefaultValue> elements;
    // Struct assignment names parallel elements. Missing fields retain schema defaults.
    std::vector<std::string> names;
};
enum class FieldStorage { none, data, pointer };
struct FieldLayout {
    std::string name;
    std::uint16_t ordinal=0;
    ResolvedType type;
    DefaultValue default_value;
    FieldStorage storage=FieldStorage::none;
    std::uint64_t bit_offset=0;
    std::uint16_t pointer_index=0;
    std::optional<std::uint16_t> discriminant;
    Location location;
};
struct StructureLayout {
    std::string name; // Schema-qualified name, separated by dots.
    std::optional<std::uint64_t> id;
    ::cx::model::capnp::StructLayout sections{};
    std::optional<std::uint64_t> discriminant_bit_offset;
    std::vector<FieldLayout> fields; // Ascending ordinal, independent of source order.
    Location location;
};
struct EnumerationLayout {
    std::string name;
    std::optional<std::uint64_t> id;
    std::vector<Enumerator> enumerators;
    Location location;
};
struct LayoutDocument {
    std::uint64_t file_id=0;
    std::vector<StructureLayout> structures;
    std::vector<EnumerationLayout> enumerations;
    std::optional<Location> file_id_location; // Original source @ position when available.
};
struct LayoutOptions {
    std::size_t max_declarations=4096;
    std::size_t max_fields=65536;
    std::size_t max_default_values=100000;
    std::size_t max_depth=64;
    bool require_file_id=true;
};
// Pure schema computation. Imports must be resolved by a future document-set API;
// groups and generic or interface-valued fields require their corresponding bindings.
std::expected<LayoutDocument,Error> layout_document(const Document&,LayoutOptions options={});
} // namespace cx::model::capnp::schema
