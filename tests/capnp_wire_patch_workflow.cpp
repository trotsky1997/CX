// SPDX-License-Identifier: Apache-2.0
#include <cx/model/capnp_schema_tools.hpp>
#include <algorithm>
#include <cassert>
#include <iostream>
namespace schema=cx::model::capnp::schema;
namespace dynamic=cx::model::capnp::dynamic;
namespace wire=cx::model::capnp::impl;
using P=dynamic::PathElement;
int main() {
    auto document=schema::parse(R"(@0xabcdef1234567890;
      struct Child { count @0 :Int32 = -7; name @1 :Text = "child"; }
      struct Root { title @0 :Text; child @1 :Child; items @2 :List(Child);
        union { quiet @3 :Void; selected @4 :Child; }
      })");
    assert(document);
    auto layout=schema::layout_document(*document);assert(layout);
    const auto& root_layout=layout->structures.back();
    assert(root_layout.name=="Root" && root_layout.discriminant_bit_offset);
    auto json=cx::json::parse(R"({"title":"keep","items":[{"count":1,"name":"first"},{"count":2,"name":"second"}],"quiet":null})");
    assert(json);
    auto original=dynamic::encode(*json,*layout,"Root");assert(original);
    auto initial=wire::Reader::parse(*original);assert(initial);
    auto root=initial->root().as_struct();assert(root);
    assert(root->pointer(root_layout.fields[1].pointer_index).is_null() &&
           *root->scalar<std::uint16_t>(*root_layout.discriminant_bit_offset)==0);
    auto snapshot=original->clone();
    auto edit=[&](const cx::Buffer& input,std::vector<P> path,cx::json::value value) {
        auto prior=input.clone();
        auto next=dynamic::patch(input.bytes(),*layout,"Root",path,value);
        assert(next && std::ranges::equal(input.bytes(),prior.bytes()));
        return std::move(*next);
    };
    auto materialized=edit(*original,{std::string("child"),std::string("count")},4);
    auto first=wire::Reader::parse(materialized);assert(first);
    auto first_root=first->root().as_struct();assert(first_root);
    auto child=first_root->pointer(root_layout.fields[1].pointer_index).as_struct();
    assert(child && *child->scalar<std::int32_t>(0,-7)==4 &&
           *child->pointer(0).text("child")=="child");
    auto changed=edit(materialized,{std::string("items"),std::size_t(1),std::string("count")},99);
    auto second=wire::Reader::parse(changed);assert(second);
    auto second_root=second->root().as_struct();assert(second_root);
    auto list=second_root->pointer(root_layout.fields[2].pointer_index).as_list();
    assert(list && list->element_size()==wire::ElementSize::composite && list->size()==2);
    auto a=list->structure(0);auto b=list->structure(1);
    assert(a && b && *a->scalar<std::int32_t>(0,-7)==1 &&
           *b->scalar<std::int32_t>(0,-7)==99 && *b->pointer(0).text("child")=="second");
    auto selected=edit(changed,{std::string("selected"),std::string("count")},77);
    auto third=wire::Reader::parse(selected);assert(third);
    auto third_root=third->root().as_struct();assert(third_root);
    assert(*third_root->scalar<std::uint16_t>(*root_layout.discriminant_bit_offset)==1);
    auto active=third_root->pointer(root_layout.fields[4].pointer_index).as_struct();
    assert(active && *active->scalar<std::int32_t>(0,-7)==77 &&
           *third_root->pointer(root_layout.fields[0].pointer_index).text()=="keep");
    auto before_failure=selected.clone();
    auto reject=[&](std::vector<P> path,cx::json::value replacement,dynamic::ErrorCode code) {
        auto result=dynamic::patch(selected.bytes(),*layout,"Root",path,replacement);
        assert(!result && result.error().code==code && std::ranges::equal(selected.bytes(),before_failure.bytes()));
    };
    reject({std::string("items"),std::size_t(2)},nullptr,dynamic::ErrorCode::out_of_range);
    reject({std::string("title")},42,dynamic::ErrorCode::type_mismatch);
    reject({std::string("absent")},0,dynamic::ErrorCode::unknown_field);
    assert(std::ranges::equal(original->bytes(),snapshot.bytes()));
    auto final=dynamic::decode(selected.bytes(),*layout,"Root");
    assert(final && final->at("child").at("count").integer()==4 &&
           final->at("items").at(1).at("count").integer()==99 &&
           final->at("selected").at("count").integer()==77 &&
           !final->as<cx::json::object>().contains("quiet"));
    std::cout<<"PASS Capnp dynamic wire patch composed owning Reader/Writer workflow\n"
             <<"Observed original_bytes="<<original->size()<<" final_bytes="<<selected.size()
             <<" successful_edits=3 null_materialized=1 list_length="<<list->size()
             <<" initial_tag=0 final_tag=1 failures_preserved=3 original_preserved=1\n";
}
