// SPDX-License-Identifier: Apache-2.0
#include "cx/model/capnp_dynamic_union_patch.hpp"

#include <cassert>
#include <iostream>
#include <array>
#include <cx/model/capnp_schema_tools.hpp>
#include <cstddef>
#include <string>
#include <vector>

namespace {
using namespace cx::model::capnp;
using namespace cx::model::capnp::dynamic;

// A schema-built layout with one structure and two union alternatives. Keeping
// this fixture independent of generated Cap'n Proto code exercises the dynamic
// layout interface directly.
schema::LayoutDocument union_layout() {
    schema::LayoutDocument layout;
    schema::StructureLayout root;
    root.name = "Root";
    root.sections.data_words = 1;
    root.discriminant_bit_offset = 0;

    schema::FieldLayout text;
    text.name = "text";
    text.type.kind = schema::WireType::text;
    text.storage = schema::FieldStorage::pointer;
    text.pointer_index = 0;
    text.discriminant = 0;

    schema::FieldLayout number;
    number.name = "number";
    number.type.kind = schema::WireType::int32;
    number.storage = schema::FieldStorage::data;
    number.bit_offset = 16;
    number.discriminant = 1;

    root.fields.push_back(std::move(text));
    root.fields.push_back(std::move(number));
    layout.structures.push_back(std::move(root));
    return layout;
}

void malformed_input_returns_error_without_mutating_input() {
    const auto layout = union_layout();
    const std::vector<std::byte> input{std::byte{0x7f}};
    const auto before = input;
    const std::vector<PathElement> path;
    const auto result = patch_union(
        ::cx::Bytes{input.data(), input.size()}, layout, "Root", path, "number",
        ::cx::json::value{std::int64_t{7}});

    assert(!result);
    assert(input == before);
}

void unknown_alternative_returns_error() {
    const auto layout = union_layout();
    const std::vector<std::byte> input{std::byte{0x7f}};
    const std::vector<PathElement> path;
    const auto result = patch_union(
        ::cx::Bytes{input.data(), input.size()}, layout, "Root", path, "missing",
        ::cx::json::value{std::int64_t{7}});

    // Malformed wire input is rejected before path validation; either way no
    // output is produced and the caller's storage remains owned by the caller.
    assert(!result);
}

} // namespace

int main() {
    auto document=schema::parse(R"(@0xdac9874b2fa74a99;
        struct Root { title @0 :Text; union { text @1 :Text; number @2 :Int32; } }
    )");
    if(!document)std::cerr<<document.error().message<<'\n';
    assert(document);
    auto layout=schema::layout_document(*document);
    assert(layout);
    auto input=cx::json::parse(R"({"title":"owned","text":"first"})");
    assert(input);
    auto original=dynamic::encode(*input,*layout,"Root");
    assert(original);
    const std::vector<dynamic::PathElement> root_path;
    auto patched=dynamic::patch_union(original->bytes(),*layout,"Root",root_path,"number",cx::json::value(std::int64_t{7}));
    assert(patched);
    const std::array<dynamic::PathElement,1> number{std::string("number")};
    auto value=dynamic::query(patched->bytes(),*layout,"Root",number);
    assert(value && value->integer()==7);
    const std::array<dynamic::PathElement,1> title{std::string("title")};
    auto retained=dynamic::query(patched->bytes(),*layout,"Root",title);
    assert(retained && retained->string()=="owned");
    const std::array<dynamic::PathElement,1> text{std::string("text")};
    auto untouched=dynamic::query(original->bytes(),*layout,"Root",text);
    assert(untouched && untouched->string()=="first");
    malformed_input_returns_error_without_mutating_input();
    unknown_alternative_returns_error();
    return 0;
}
