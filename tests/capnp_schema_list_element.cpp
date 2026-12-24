// SPDX-License-Identifier: Apache-2.0
#include "cx/model/capnp_schema_list_element.hpp"
#include <cstdlib>

#include <cassert>
#include <utility>

namespace {
using namespace cx::model::capnp::schema;

constexpr char source[] = R"capnp(
@0xd9e3aa75f140bc21;
struct Item {
  value @0 :UInt32;
  enum State {
    ready @0;
    done @1;
  }
}
struct Root {
  numbers @0 :List(UInt16);
  items @1 :List(Item);
  states @2 :List(List(Item.State));
  matrix @3 :List(List(List(Text)));
  plain @4 :Bool;
}
)capnp";

const FieldLayout& field_named(const LayoutDocument& document, const char* name) {
    for (const auto& structure : document.structures) {
        if (structure.name != "Root") continue;
        for (const auto& field : structure.fields)
            if (field.name == name) return field;
    }
    assert(false && "fixture field missing");
    std::abort();
}

ResolvedType list_of(ResolvedType element) {
    return {WireType::list, {}, {std::move(element)}};
}

void expect_error(const LayoutDocument& document, const ResolvedType& type,
                  ListElementError error) {
    auto result = describe_list_element(document, type);
    assert(!result && result.error() == error);
}

void test_source_fixture() {
    auto parsed = parse(source);
    assert(parsed);
    auto layout = layout_document(*parsed);
    assert(layout);

    auto numbers = describe_list_element(*layout, field_named(*layout, "numbers"));
    assert(numbers && numbers->list_depth == 1);
    assert(numbers->element_type.kind == WireType::uint16);
    assert(numbers->leaf_kind == WireType::uint16);
    assert(!numbers->declaration_target);

    auto items = describe_list_element(*layout, field_named(*layout, "items"));
    assert(items && items->list_depth == 1);
    assert(items->element_type.kind == WireType::structure);
    assert(items->declaration_target);
    assert(items->declaration_target->kind == WireType::structure);
    assert(items->declaration_target->name == "Item");

    auto states = describe_list_element(*layout, field_named(*layout, "states"));
    assert(states && states->list_depth == 2);
    assert(states->element_type.kind == WireType::list);
    assert(states->element_type.arguments.size() == 1);
    assert(states->leaf_kind == WireType::enumeration);
    assert(states->declaration_target);
    assert(states->declaration_target->name == "Item.State");

    auto matrix = describe_list_element(*layout, field_named(*layout, "matrix"));
    assert(matrix && matrix->list_depth == 3);
    assert(matrix->leaf_kind == WireType::text);
    assert(!matrix->declaration_target);

    auto plain = describe_list_element(*layout, field_named(*layout, "plain"));
    assert(!plain && plain.error() == ListElementError::not_a_list);

    // Descriptions retain their data independently of the source layout.
    layout->structures.clear();
    layout->enumerations.clear();
    assert(items->declaration_target->name == "Item");
    assert(states->element_type.arguments.front().declaration == "Item.State");
}

void test_malformed_types() {
    LayoutDocument document;
    expect_error(document, {WireType::boolean, {}, {}}, ListElementError::not_a_list);
    expect_error(document, {WireType::list, {}, {}}, ListElementError::missing_element);
    expect_error(document, list_of({WireType::list, {}, {}}), ListElementError::missing_element);
    expect_error(document, {WireType::list, {}, {{WireType::text, {}, {}},
        {WireType::data, {}, {}}}}, ListElementError::multiple_elements);
    expect_error(document, list_of({WireType::text, {}, {{WireType::data, {}, {}}}}),
                 ListElementError::unexpected_arguments);
    expect_error(document, list_of({static_cast<WireType>(-1), {}, {}}),
                 ListElementError::unknown_type);
    expect_error(document, list_of({WireType::structure, {}, {}}),
                 ListElementError::missing_declaration);
    expect_error(document, list_of({WireType::structure, "Missing", {}}),
                 ListElementError::unknown_declaration);

    StructureLayout structure;
    structure.name = "Item";
    structure.id = 123;
    document.structures.push_back(structure);
    auto type = list_of({WireType::structure, "Item", {}});
    auto result = describe_list_element(document, type);
    assert(result && result->declaration_target);
    assert(result->declaration_target->id == 123);
    expect_error(document, list_of({WireType::enumeration, "Item", {}}),
                 ListElementError::declaration_kind_mismatch);
    EnumerationLayout enumeration;
    enumeration.name = "Item";
    document.enumerations.push_back(enumeration);
    expect_error(document, type, ListElementError::ambiguous_declaration);
}
} // namespace

int main() {
    test_source_fixture();
    test_malformed_types();
}
