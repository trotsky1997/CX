// SPDX-License-Identifier: Apache-2.0
#include "support/cx/model/capnp_schema_field_lookup.hpp"
#include <cassert>
#include <iostream>
#include <cstdint>
#include <string>
#include <vector>

using namespace cx::model::capnp::schema;

int main() {
    auto parsed = parse(R"capnp(
        @0xbabecafef00d1234;
        struct Container {
            struct Item { value @0 :Text; }
            items @0 :List(Item);
            union {
                empty @1 :Void;
                number @2 :UInt32;
            }
        }
        struct Other {
            struct Item { value @0 :UInt64; }
        }
        enum Color { red @0; blue @1; }
    )capnp");
    assert(parsed);
    DeclarationIdentity container = std::vector<std::string>{"Container"};
    DeclarationIdentity item = std::vector<std::string>{"Container", "Item"};
    auto list = lookup_field(*parsed, container, std::uint16_t{0});
    assert(list && list->field.name == "items");
    assert(list->field.type.name == "List");
    assert(list->field.type.arguments.size() == 1);
    assert(list->field.type.arguments[0].name == "Item");
    auto arm = lookup_field(*parsed, container, std::string{"number"});
    assert(arm && arm->field.union_member && arm->field.type.name == "UInt32");
    auto nested = lookup_field(*parsed, item, std::string{"value"});
    assert(nested && nested->field.type.name == "Text");
    auto absent = lookup_field(*parsed, std::vector<std::string>{"Item"}, std::uint16_t{0});
    assert(!absent && absent.error() == LookupError::unknown_declaration);
    auto missing = lookup_field(*parsed, container, std::string{"missing"});
    assert(!missing && missing.error() == LookupError::unknown_field);
    auto enumeration = lookup_field(*parsed, std::vector<std::string>{"Color"}, std::uint16_t{0});
    assert(!enumeration && enumeration.error() == LookupError::not_a_structure);

    // Exercise explicit IDs and ambiguity even for documents assembled by callers.
    auto& root = parsed->declarations[0];
    root.id = 42;
    auto by_id = lookup_field(*parsed, std::uint64_t{42}, std::string{"items"});
    assert(by_id && by_id->declaration_id == 42);
    parsed->declarations[1].id = 42;
    auto duplicate_id = lookup_field(*parsed, std::uint64_t{42}, std::uint16_t{0});
    assert(!duplicate_id && duplicate_id.error() == LookupError::ambiguous_declaration);
    root.fields.push_back(root.fields[0]);
    auto duplicate_field = lookup_field(*parsed, container, std::uint16_t{0});
    assert(!duplicate_field && duplicate_field.error() == LookupError::ambiguous_field);
    parsed->declarations.push_back(root);
    auto duplicate_path = lookup_field(*parsed, container, std::string{"items"});
    assert(!duplicate_path && duplicate_path.error() == LookupError::ambiguous_declaration);
    parsed = std::unexpected(Error{}); // Destroy the contained source document.
    assert(nested->field.type.name == "Text");
    assert(by_id->field.name == "items");
    constexpr std::string_view source=R"capnp(@1;
struct Outer {
  struct Box(T,U) @0xaabbccddeeff0011 $tag("box") {
    value @0 :List(T) $tag("field");
  }
}
struct Plain { value @0 :UInt16; }
)capnp";
    std::optional<FieldDescription> owned;
    {
        auto doc=parse(source);
        assert(doc);
        auto box=lookup_field(*doc,std::vector<std::string>{"Outer","Box"},std::uint16_t{0});
        auto explicit_id=lookup_field(*doc,0xaabbccddeeff0011ULL,std::string("value"));
        assert(box && explicit_id && box->generic_parameters==explicit_id->generic_parameters);
        auto plain=lookup_field(*doc,std::vector<std::string>{"Plain"},std::uint16_t{0});
        assert(plain && plain->generic_parameters.empty() && plain->declaration_annotations.empty());
        owned=std::move(*box);
    }
    assert(owned && (owned->generic_parameters==std::vector<std::string>{"T","U"}));
    assert(owned->declaration_location.offset==source.find("struct Box"));
    assert(owned->declaration_annotations.size()==1 &&
           owned->declaration_annotations[0].expression=="\"box\"" &&
           owned->declaration_annotations[0].location.offset==source.find("$tag(\"box"));
    assert(owned->field.annotations.size()==1 && owned->field.annotations[0].expression=="\"field\"");
    assert(owned->field.type.arguments[0].name=="T");
    std::cout << "PASS Capnp field lookup owns declaration source metadata\n";
}
