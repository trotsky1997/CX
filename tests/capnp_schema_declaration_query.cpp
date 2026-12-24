// SPDX-License-Identifier: Apache-2.0
#include <cx/model/capnp_schema_declaration_query.hpp>

#include <cassert>
#include <cstdint>
#include <optional>
#include <string>
#include <string_view>
#include <utility>
#include <vector>

namespace {

using namespace cx::model::capnp::schema;

Document parse_or_fail(std::string_view source) {
    auto parsed = parse(source);
    assert(parsed.has_value());
    return std::move(*parsed);
}

void test_query_by_exact_path_and_nested_children() {
    const Document doc = parse_or_fail(R"capnp(
@0x85150b117366d14b;

struct Outer @0x9a1b2c3d4e5f6071 {
  value @0 :UInt32;

  struct Inner @0xa1b2c3d4e5f60712 {
    label @0 :Text;
  }

  enum Mode @0xb1b2c3d4e5f60713 {
    fast @0;
    safe @1;
  }
}

enum TopEnum @0xc1b2c3d4e5f60714 {
  alpha @0;
  beta @1;
}
)capnp");

    const auto outer = query_declaration(doc, std::vector<std::string>{"Outer"});
    assert(outer.has_value());
    assert(outer->kind == Kind::structure);
    assert(outer->name == "Outer");
    assert((outer->declaration_path == std::vector<std::string>{"Outer"}));
    assert(outer->declaration_id == 0x9a1b2c3d4e5f6071ULL);
    assert(outer->location.line > 1);
    assert(outer->fields.size() == 1);
    assert(outer->fields.front().name == "value");
    assert(outer->interface_methods.empty());
    assert(outer->children.size() == 2);

    const auto& inner_child = outer->children[0];
    assert(inner_child.kind == Kind::structure);
    assert(inner_child.name == "Inner");
    assert((inner_child.path == std::vector<std::string>{"Outer", "Inner"}));
    assert(inner_child.id == 0xa1b2c3d4e5f60712ULL);
    assert(inner_child.location.line > outer->location.line);
    assert(inner_child.interface_methods.empty());

    const auto& mode_child = outer->children[1];
    assert(mode_child.kind == Kind::enumeration);
    assert(mode_child.name == "Mode");
    assert((mode_child.path == std::vector<std::string>{"Outer", "Mode"}));
    assert(mode_child.id == 0xb1b2c3d4e5f60713ULL);
    assert(mode_child.location.line > inner_child.location.line);
    assert(mode_child.interface_methods.empty());

    const auto inner = query_declaration(doc, std::vector<std::string>{"Outer", "Inner"});
    assert(inner.has_value());
    assert(inner->kind == Kind::structure);
    assert(inner->children.empty());
    assert(inner->fields.size() == 1);
    assert(inner->fields.front().name == "label");

    const auto mode = query_declaration(doc, std::vector<std::string>{"Outer", "Mode"});
    assert(mode.has_value());
    assert(mode->kind == Kind::enumeration);
    assert(mode->children.empty());
    assert(mode->enumerators.size() == 2);
    assert(mode->enumerators[0].name == "fast");
    assert(mode->enumerators[1].name == "safe");
}

void test_query_by_explicit_id() {
    const Document doc = parse_or_fail(R"capnp(
@0x85150b117366d14b;

struct Outer @0x9a1b2c3d4e5f6071 {
  struct Inner @0xa1b2c3d4e5f60712 {
    label @0 :Text;
  }
}

enum TopEnum @0xc1b2c3d4e5f60714 {
  alpha @0;
}
)capnp");

    const auto inner = query_declaration(doc, 0xa1b2c3d4e5f60712ULL);
    assert(inner.has_value());
    assert(inner->kind == Kind::structure);
    assert((inner->declaration_path == std::vector<std::string>{"Outer", "Inner"}));
    assert(inner->declaration_id == 0xa1b2c3d4e5f60712ULL);

    const auto field = lookup_field(doc, inner->declaration_path, std::string{"label"});
    assert(field.has_value());
    assert(field->declaration_id == inner->declaration_id);

    const auto top_enum = query_declaration(doc, 0xc1b2c3d4e5f60714ULL);
    assert(top_enum.has_value());
    assert(top_enum->kind == Kind::enumeration);
    assert((top_enum->declaration_path == std::vector<std::string>{"TopEnum"}));
    assert(top_enum->enumerators.size() == 1);
}

void test_unknown_declarations() {
    const Document doc = parse_or_fail(R"capnp(
@0x85150b117366d14b;

struct Outer {
  struct Inner {
    flag @0 :Bool;
  }
}
)capnp");

    const auto partial = query_declaration(doc, std::vector<std::string>{"Inner"});
    assert(!partial.has_value() && partial.error() == LookupError::unknown_declaration);

    const auto empty_path = query_declaration(doc, std::vector<std::string>{});
    assert(!empty_path.has_value() && empty_path.error() == LookupError::unknown_declaration);

    const auto missing_name = query_declaration(doc, std::vector<std::string>{"Missing"});
    assert(!missing_name.has_value() && missing_name.error() == LookupError::unknown_declaration);

    const auto missing_id = query_declaration(doc, 0xf1b2c3d4e5f60799ULL);
    assert(!missing_id.has_value() && missing_id.error() == LookupError::unknown_declaration);

    const auto unnumbered_id = query_declaration(doc, 0ULL);
    assert(!unnumbered_id.has_value() && unnumbered_id.error() == LookupError::unknown_declaration);

    const auto valid_unnumbered = query_declaration(doc, std::vector<std::string>{"Outer", "Inner"});
    assert(valid_unnumbered.has_value());
    assert(!valid_unnumbered->declaration_id.has_value());
}

void test_ambiguous_declarations() {
    Document doc = parse_or_fail(R"capnp(
@0x85150b117366d14b;

struct First @0x9a1b2c3d4e5f6071 {
  a @0 :UInt32;
}

struct Second @0xa1b2c3d4e5f60712 {
  b @0 :UInt32;
}
)capnp");

    doc.declarations.push_back(doc.declarations[0]);
    doc.declarations.back().id = 0xb1b2c3d4e5f60713ULL;
    const auto dup_path = query_declaration(doc, std::vector<std::string>{"First"});
    assert(!dup_path.has_value() && dup_path.error() == LookupError::ambiguous_declaration);

    doc.declarations[1].id = 0x9a1b2c3d4e5f6071ULL;
    const auto dup_id = query_declaration(doc, 0x9a1b2c3d4e5f6071ULL);
    assert(!dup_id.has_value() && dup_id.error() == LookupError::ambiguous_declaration);
}

void test_owned_result_survives_document_destruction() {
    std::optional<DeclarationDescription> owned;
    {
        const Document doc = parse_or_fail(R"capnp(
@0x85150b117366d14b;

struct Parent @0x9a1b2c3d4e5f6071 {
  count @0 :UInt16;
  struct Child @0xa1b2c3d4e5f60712 {
    active @0 :Bool;
  }
}
)capnp");
        const std::vector<cx::model::capnp::interface_index::Index> empty_indices(1);
        auto result = query_declaration(
            doc, std::vector<std::string>{"Parent"}, empty_indices);
        assert(result.has_value());
        owned = std::move(*result);
    }

    assert(owned.has_value());
    assert(owned->name == "Parent");
    assert((owned->declaration_path == std::vector<std::string>{"Parent"}));
    assert(owned->declaration_id == 0x9a1b2c3d4e5f6071ULL);
    assert(owned->fields.size() == 1);
    assert(owned->children.size() == 1);
    assert(owned->children[0].name == "Child");
    assert(owned->children[0].kind == Kind::structure);
    assert(owned->children[0].interface_methods.empty());
}

} // namespace

int main() {
    test_query_by_exact_path_and_nested_children();
    test_query_by_explicit_id();
    test_unknown_declarations();
    test_ambiguous_declarations();
    test_owned_result_survives_document_destruction();
    return 0;
}
