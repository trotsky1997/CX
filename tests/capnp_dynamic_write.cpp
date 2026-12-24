// SPDX-License-Identifier: Apache-2.0
#include <cx/model/capnp_dynamic_write.hpp>
#include <cstdlib>
#include <iostream>
#include <limits>

namespace cap = cx::model::capnp;
namespace dyn = cx::model::capnp::dynamic;
namespace schema = cx::model::capnp::schema;
namespace wire = cx::model::capnp::impl;
using V = dyn::detail::Value;
using W = schema::WireType;

static void require(bool condition, const char* message) {
    if (!condition) {
        std::cerr << message << '\n';
        std::abort();
    }
}
static schema::ResolvedType type(W kind, std::string declaration = {}) {
    schema::ResolvedType t;
    t.kind = kind;
    t.declaration = std::move(declaration);
    return t;
}
static schema::FieldLayout data(std::string name, std::uint16_t ordinal, W kind,
                                std::uint64_t bit, std::uint64_t def = 0) {
    schema::FieldLayout f;
    f.name = std::move(name);
    f.ordinal = ordinal;
    f.type = type(kind);
    f.storage = schema::FieldStorage::data;
    f.bit_offset = bit;
    f.default_value.bits = def;
    return f;
}
static schema::FieldLayout ptr(std::string name, std::uint16_t ordinal,
                               schema::ResolvedType t, std::uint16_t index) {
    schema::FieldLayout f;
    f.name = std::move(name);
    f.ordinal = ordinal;
    f.type = std::move(t);
    f.storage = schema::FieldStorage::pointer;
    f.pointer_index = index;
    return f;
}
static V object(V::Object fields) { return V{std::move(fields)}; }
static V array(V::Array items) { return V{std::move(items)}; }
static V str(const char* text) { return V{std::string(text)}; }
static V u(std::uint64_t n) { return V{n}; }
static V i(std::int64_t n) { return V{n}; }
static schema::LayoutDocument fixture() {
    schema::LayoutDocument doc;
    schema::StructureLayout child;
    child.name = "Child";
    child.sections = {1, 0};
    child.fields = {data("number", 0, W::int16, 0, 7)};
    doc.structures.push_back(child);
    schema::StructureLayout root;
    root.name = "Root";
    root.sections = {2, 5};
    root.discriminant_bit_offset = 64;
    auto numbers = type(W::list);
    numbers.arguments.push_back(type(W::uint32));
    auto children = type(W::list);
    children.arguments.push_back(type(W::structure, "Child"));
    auto arm_a = data("a", 7, W::uint16, 80);
    arm_a.discriminant = 0;
    auto arm_b = ptr("b", 8, type(W::text), 4);
    arm_b.discriminant = 1;
    root.fields = {data("signed", 0, W::int32, 0, 0xffffffffu),
                   data("flag", 1, W::boolean, 32, 1),
                   ptr("name", 2, type(W::text), 0),
                   ptr("bytes", 3, type(W::data), 1),
                   ptr("child", 4, type(W::structure, "Child"), 2),
                   ptr("numbers", 5, numbers, 3),
                   ptr("children", 6, children, 4), arm_a, arm_b};
    // The two pointer fields use distinct slots even when one is a union arm.
    root.sections.pointer_count = 6;
    root.fields.back().pointer_index = 5;
    doc.structures.push_back(root);
    return doc;
}
static dyn::Result<cx::Buffer> encode(const V& value, const schema::LayoutDocument& doc,
                                      dyn::Options options = {}) {
    return dyn::detail::encode_value(value, doc, "Root", options);
}
int main() {
    auto doc = fixture();
    auto input = object({{"signed", i(-42)}, {"flag", V{false}}, {"name", str("hello")},
        {"bytes", array({u(0), u(255), u(17)})},
        {"child", object({{"number", i(-12)}})},
        {"numbers", array({u(0), u(0x12345678), u(4294967295ULL)})},
        {"children", array({object({{"number", i(9)}}), object({})})}, {"b", str("active")}});
    auto output = encode(input, doc);
    require(bool(output), "encoding failed");
    auto reader = wire::Reader::parse(output->bytes());
    require(bool(reader), "frame parse failed");
    auto root = reader->root().as_struct();
    require(bool(root), "root parse failed");
    auto signed_value = root->scalar<std::int32_t>(0, -1);
    auto flag = root->scalar<bool>(32, true);
    auto tag = root->scalar<std::uint16_t>(64);
    require(signed_value && *signed_value == -42, "signed default XOR failed");
    require(flag && !*flag, "Boolean default XOR failed");
    require(tag && *tag == 1, "union tag failed");
    auto name = root->pointer(0).text();
    auto bytes = root->pointer(1).data();
    require(name && *name == "hello", "text failed");
    require(bytes && bytes->size() == 3 && (*bytes)[1] == std::byte{255}, "data failed");
    auto child = root->pointer(2).as_struct();
    require(bool(child), "child failed");
    auto number = child->scalar<std::int16_t>(0, 7);
    require(number && *number == -12, "nested scalar failed");
    auto numbers = root->pointer(3).as_list();
    require(numbers && numbers->size() == 3, "scalar list failed");
    auto last = numbers->scalar<std::uint32_t>(2);
    require(last && *last == UINT32_MAX, "list value failed");
    auto children = root->pointer(4).as_list();
    require(children && children->size() == 2, "struct list failed");
    auto second = children->structure(1);
    require(bool(second), "struct list element failed");
    auto default_number = second->scalar<std::int16_t>(0, 7);
    require(default_number && *default_number == 7, "omitted default failed");
    auto active = root->pointer(5).text();
    require(active && *active == "active", "union pointer failed");

    auto bad = encode(object({{"child", object({{"number", i(40000)}})}}), doc);
    require(!bad && bad.error().code == dyn::ErrorCode::out_of_range &&
            bad.error().path == "$[\"child\"][\"number\"]", "nested range diagnostic failed");
    bad = encode(object({{"a", u(3)}, {"b", str("x")}}), doc);
    require(!bad && bad.error().code == dyn::ErrorCode::conflicting_union, "union conflict failed");
    bad = encode(object({{"flag", u(1)}}), doc);
    require(!bad && bad.error().code == dyn::ErrorCode::type_mismatch, "Boolean type check failed");
    bad = encode(object({{"missing", V{}}}), doc);
    require(!bad && bad.error().code == dyn::ErrorCode::unknown_field, "unknown field failed");
    bad = encode(object({{"flag", V{true}}, {"flag", V{false}}}), doc);
    require(!bad && bad.error().code == dyn::ErrorCode::duplicate_field, "duplicate field failed");
    bad = encode(object({{"bytes", array({u(256)})}}), doc);
    require(!bad && bad.error().code == dyn::ErrorCode::out_of_range &&
            bad.error().path == "$[\"bytes\"][0]", "byte range failed");
    dyn::Options limited;
    limited.max_values = 2;
    bad = encode(input, doc, limited);
    require(!bad && bad.error().code == dyn::ErrorCode::limit, "value limit failed");
    auto invalid = doc;
    invalid.structures.back().fields[0].bit_offset = 127;
    bad = encode(object({}), invalid);
    require(!bad && bad.error().code == dyn::ErrorCode::invalid_layout, "layout check failed");
    auto missing = dyn::detail::encode_value(object({}), doc, "Missing", {});
    require(!missing && missing.error().code == dyn::ErrorCode::unknown_root, "root lookup failed");

    schema::EnumerationLayout colors;
    colors.name = "Color";
    colors.enumerators.push_back(schema::Enumerator{"red", 0});
    colors.enumerators.push_back(schema::Enumerator{"blue", 1});
    doc.enumerations.push_back(colors);
    auto& fields = doc.structures.back().fields;
    auto color = data("color", 9, W::uint16, 96);
    color.type = type(W::enumeration, "Color");
    fields.push_back(color);
    auto color_output = encode(object({{"color", str("blue")}}), doc);
    require(bool(color_output), "enum encoding failed");
    auto color_reader = wire::Reader::parse(color_output->bytes());
    require(bool(color_reader), "enum frame failed");
    auto color_root = color_reader->root().as_struct();
    require(bool(color_root), "enum root failed");
    auto ordinal = color_root->scalar<std::uint16_t>(96);
    require(ordinal && *ordinal == 1, "enum ordinal failed");
    bad = encode(object({{"color", str("green")}}), doc);
    require(!bad && bad.error().code == dyn::ErrorCode::unknown_enum, "enum error failed");
}
