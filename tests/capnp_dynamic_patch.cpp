// SPDX-License-Identifier: Apache-2.0
#include <cx/model/capnp_schema_tools.hpp>
#include <algorithm>
#include <array>
#include <cassert>

namespace schema=cx::model::capnp::schema;
namespace dynamic=cx::model::capnp::dynamic;
int main(){
    auto document=schema::parse(R"(@0xb3c0e9a47d812f65;
      struct Child { count @0 :Int32 = -7; name @1 :Text = "child"; }
      struct Root { count @0 :UInt32 = 5; title @1 :Text; child @2 :Child; items @3 :List(Child);
        union { quiet @4 :Void; selected @5 :Child; }
      })");assert(document);
    auto layout=schema::layout_document(*document);assert(layout);
    auto input=cx::json::parse(R"({"count":11,"title":"kept","items":[{"count":1},{"count":2}],"quiet":null})");assert(input);
    auto original=dynamic::encode(*input,*layout,"Root");assert(original);auto before=original->clone();
    const std::array<dynamic::PathElement,3> list_path{std::string("items"),std::size_t(1),std::string("count")};
    auto changed=dynamic::patch(original->bytes(),*layout,"Root",list_path,cx::json::value(99));assert(changed);
    auto decoded=dynamic::decode(changed->bytes(),*layout,"Root");assert(decoded);
    assert(decoded->at("items").at(1).at("count").integer()==99&&decoded->at("items").at(0).at("count").integer()==1);
    assert(decoded->at("title").string()=="kept"&&decoded->at("count").integer()==11);
    const std::array<dynamic::PathElement,2> child_path{std::string("child"),std::string("count")};
    auto materialized=dynamic::patch(original->bytes(),*layout,"Root",child_path,cx::json::value(4));assert(materialized);
    auto child=dynamic::decode(materialized->bytes(),*layout,"Root");assert(child);
    assert(child->at("child").at("count").integer()==4&&child->at("child").at("name").string()=="child");
    const std::array<dynamic::PathElement,2> union_path{std::string("selected"),std::string("count")};
    auto selected=dynamic::patch(original->bytes(),*layout,"Root",union_path,cx::json::value(77));assert(selected);
    auto active=dynamic::decode(selected->bytes(),*layout,"Root");assert(active);
    assert(active->at("selected").at("count").integer()==77&&!active->as<cx::json::object>().contains("quiet"));
    const std::array<dynamic::PathElement,1> quiet_path{std::string("quiet")};
    auto reset=dynamic::patch(selected->bytes(),*layout,"Root",quiet_path,cx::json::value(nullptr));assert(reset);
    auto quiet=dynamic::decode(reset->bytes(),*layout,"Root");assert(quiet&&quiet->as<cx::json::object>().contains("quiet"));
    const std::array<dynamic::PathElement,1> missing{std::string("absent")};
    auto unknown=dynamic::patch(original->bytes(),*layout,"Root",missing,cx::json::value(1));
    assert(!unknown&&unknown.error().code==dynamic::ErrorCode::unknown_field&&unknown.error().path=="$[\"absent\"]");
    const std::array<dynamic::PathElement,2> beyond{std::string("items"),std::size_t(2)};
    auto range=dynamic::patch(original->bytes(),*layout,"Root",beyond,cx::json::value(nullptr));assert(!range&&range.error().code==dynamic::ErrorCode::out_of_range);
    assert(!dynamic::patch(original->bytes(),*layout,"Root",{},cx::json::value(1)));
    assert(!dynamic::patch(original->bytes(),*layout,"Root",child_path,cx::json::value("wrong")));
    dynamic::Options limited;limited.max_values=2;
    assert(!dynamic::patch(original->bytes(),*layout,"Root",child_path,cx::json::value(1),limited));
    assert(std::equal(original->bytes().begin(),original->bytes().end(),before.bytes().begin(),before.bytes().end()));
}
