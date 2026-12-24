// SPDX-License-Identifier: Apache-2.0
#include <cx/model/capnp_schema_tools.hpp>
#include <array>
#include <cassert>
#include <iostream>

namespace schema=cx::model::capnp::schema;
namespace dynamic=cx::model::capnp::dynamic;

int main() {
    auto document=schema::parse(R"(@0xc6e945f30aab981d;
        struct Root { title @0 :Text = "untouched"; items @1 :List(Item);
          union { idle @2 :Void; active @3 :UInt32; } nested @4 :List(List(UInt32)); }
        struct Item { name @0 :Text; count @1 :UInt32 = 7; }
    )");
    if(!document)std::cerr<<document.error().message<<'\n';
    assert(document);
    auto layout=schema::layout_document(*document);
    assert(layout);
    auto input=cx::json::parse(R"({"title":"preserve","items":[{"name":"a","count":1},{"name":"b","count":2},{"name":"c","count":3}],"active":9,"nested":[[1,2]]})");
    auto replacement=cx::json::parse(R"({"name":"new","count":8})");
    assert(input && replacement);
    auto original=dynamic::encode(*input,*layout,"Root");
    assert(original);
    const std::array<dynamic::PathElement,1> items{std::string("items")};
    auto inserted=dynamic::list_insert(original->bytes(),*layout,"Root",items,1,*replacement);
    auto replaced=dynamic::list_replace(original->bytes(),*layout,"Root",items,1,*replacement);
    auto erased=dynamic::list_erase(original->bytes(),*layout,"Root",items,1);
    assert(inserted && replaced && erased);
    auto name=[&](const cx::Buffer& message,std::size_t i) {
        const std::array<dynamic::PathElement,3> path{std::string("items"),i,std::string("name")};
        return dynamic::query(message.bytes(),*layout,"Root",path);
    };
    assert(name(*inserted,1)->string()=="new" && name(*inserted,2)->string()=="b" && name(*inserted,3)->string()=="c");
    assert(name(*replaced,1)->string()=="new" && name(*replaced,2)->string()=="c");
    assert(name(*erased,1)->string()=="c" && !name(*erased,2));
    assert(name(*original,1)->string()=="b");
    assert(!dynamic::list_insert(original->bytes(),*layout,"Root",items,4,*replacement));
    assert(!dynamic::list_replace(original->bytes(),*layout,"Root",items,3,*replacement));
    assert(!dynamic::list_erase(original->bytes(),*layout,"Root",items,3));
    const std::array<dynamic::PathElement,1> active{std::string("active")};
    auto value=dynamic::query(inserted->bytes(),*layout,"Root",active);
    assert(value && value->integer()==9);
}
