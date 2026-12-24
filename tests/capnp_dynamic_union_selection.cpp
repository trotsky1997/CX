// SPDX-License-Identifier: Apache-2.0
#include "cx/model/capnp_dynamic_union_selection.hpp"
#include <array>
#include <cassert>
#include <cstddef>
#include <cstdint>

namespace {
namespace dyn = cx::model::capnp::dynamic;
namespace schema = cx::model::capnp::schema;

schema::StructureLayout make_union_layout() {
    schema::StructureLayout structure;
    structure.name = "Choice";
    structure.discriminant_bit_offset = 32;

    schema::FieldLayout label;
    label.name = "label";
    label.ordinal = 0;
    label.storage = schema::FieldStorage::pointer;
    label.type.kind = schema::WireType::text;
    structure.fields.push_back(label);

    schema::FieldLayout none;
    none.name = "none";
    none.ordinal = 1;
    none.discriminant = 0;
    none.type.kind = schema::WireType::void_;
    structure.fields.push_back(none);

    schema::FieldLayout number;
    number.name = "number";
    number.ordinal = 2;
    number.discriminant = 1;
    number.storage = schema::FieldStorage::data;
    number.type.kind = schema::WireType::uint32;
    number.default_value.explicit_value = true;
    number.default_value.bits = 42;
    structure.fields.push_back(number);
    return structure;
}

void test_default_and_selection() {
    const auto structure = make_union_layout();
    std::array<std::byte, 8> data{};
    data[0] = std::byte{0x5a};
    auto initial = dyn::read_union_member(structure, data);
    assert(initial && initial->field->name == "none" && initial->discriminant == 0);
    auto selected = dyn::select_union_member(structure, data, "number");
    assert(selected && selected->field->ordinal == 2 && selected->discriminant == 1);
    assert(data[0] == std::byte{0x5a});
    assert(data[4] == std::byte{1} && data[5] == std::byte{0});
    assert(selected->field->default_value.bits == 42);
    auto active = dyn::read_union_member(structure, data);
    assert(active && active->field->name == "number");
    auto reset = dyn::select_union_member(structure, data, "none");
    assert(reset && data[4] == std::byte{0});
}

void test_errors() {
    const auto structure = make_union_layout();
    std::array<std::byte, 8> data{};
    auto unknown = dyn::select_union_member(structure, data, "missing", "$[2]");
    assert(!unknown && unknown.error().code == dyn::ErrorCode::unknown_field);
    assert(unknown.error().path == "$[2][\"missing\"]");
    auto ordinary = dyn::resolve_union_member(structure, "label");
    assert(!ordinary && ordinary.error().code == dyn::ErrorCode::type_mismatch);
    auto short_data = dyn::select_union_member(structure, std::span(data).first(5), "number");
    assert(!short_data && short_data.error().code == dyn::ErrorCode::invalid_layout);
    assert(data[4] == std::byte{0});
    data[4] = std::byte{0xff};
    auto unknown_tag = dyn::read_union_member(structure, data);
    assert(!unknown_tag && unknown_tag.error().code == dyn::ErrorCode::invalid_layout);
}

void test_layout_errors_and_byte_order() {
    auto structure = make_union_layout();
    std::array<std::byte, 8> data{};
    structure.fields[2].discriminant = 0x1234;
    auto selected = dyn::select_union_member(structure, data, "number");
    assert(selected && data[4] == std::byte{0x34} && data[5] == std::byte{0x12});
    auto active = dyn::read_union_member(structure, data);
    assert(active && active->field->name == "number");
    structure.fields[1].discriminant = 0x1234;
    auto duplicate = dyn::resolve_union_member(structure, "number");
    assert(!duplicate && duplicate.error().code == dyn::ErrorCode::invalid_layout);
    structure.discriminant_bit_offset = 33;
    auto unaligned = dyn::read_union_member(structure, data);
    assert(!unaligned && unaligned.error().code == dyn::ErrorCode::invalid_layout);
    structure.discriminant_bit_offset.reset();
    auto absent = dyn::read_union_member(structure, data);
    assert(!absent && absent.error().code == dyn::ErrorCode::invalid_layout);
}
} // namespace

int main() {
    test_default_and_selection();
    test_errors();
    test_layout_errors_and_byte_order();
}
