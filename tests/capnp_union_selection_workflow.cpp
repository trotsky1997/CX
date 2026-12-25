// SPDX-License-Identifier: Apache-2.0
#include <cx/model/capnp_dynamic_union_selection.hpp>
#include <cx/model/capnp_dynamic_read.hpp>
#include <algorithm>
#include <cassert>
#include <iostream>
namespace schema=cx::model::capnp::schema;
namespace dynamic=cx::model::capnp::dynamic;
namespace wire=cx::model::capnp::impl;
int main() {
    auto document=schema::parse(R"(@0xabcdef1234567890;
      struct Choice { marker @0 :UInt32; label @1 :Text;
        union { quiet @2 :Void; amount @3 :UInt32 = 42; }
      })");
    assert(document);
    auto layout=schema::layout_document(*document);assert(layout);
    const auto& choice=layout->structures.front();
    assert(choice.discriminant_bit_offset);
    auto input=cx::json::parse(R"({"marker":123,"label":"keep","amount":42})");
    assert(input);
    auto encoded=dynamic::encode(*input,*layout,"Choice");assert(encoded);
    auto reader=wire::Reader::parse(*encoded);assert(reader);
    auto root=reader->root().as_struct();assert(root);
    const auto start=root->position().byte;
    const auto length=std::size_t(root->layout().data_words)*8;
    auto active=dynamic::read_union_member(choice,encoded->bytes().subspan(start,length));
    assert(active && active->field->name=="amount" && active->discriminant==1 &&
           active->field->ordinal==3 && active->field->default_value.bits==42);
    assert(*root->scalar<std::uint16_t>(active->discriminant_bit_offset)==1 &&
           *root->scalar<std::uint32_t>(active->field->bit_offset)==0 &&
           *root->scalar<std::uint32_t>(active->field->bit_offset,42)==42);
    auto modified=encoded->clone();
    auto data=modified.bytes().subspan(start,length);
    auto chosen=dynamic::select_union_member(choice,data,"quiet");
    assert(chosen && chosen->discriminant==0 && chosen->field->name=="quiet");
    auto independent=dynamic::read_union_member(choice,data);
    assert(independent && independent->field->ordinal==2);
    std::size_t changed=0;
    for(std::size_t i=0;i<modified.size();++i)if(modified.bytes()[i]!=encoded->bytes()[i]) {
        assert(i==start+*choice.discriminant_bit_offset/8);++changed;
    }
    assert(changed==1);
    auto decoded=dynamic::decode(modified.bytes(),*layout,"Choice");
    assert(decoded && decoded->at("marker").integer()==123 && decoded->at("label").string()=="keep" &&
           decoded->at("quiet").is<std::nullptr_t>() && !decoded->as<cx::json::object>().contains("amount"));
    auto snapshot=modified.clone();
    auto missing=dynamic::select_union_member(choice,data,"absent","$[\"choice\"]");
    auto ordinary=dynamic::select_union_member(choice,data,"marker","$[\"choice\"]");
    assert(!missing && missing.error().code==dynamic::ErrorCode::unknown_field &&
           missing.error().path=="$[\"choice\"][\"absent\"]");
    assert(!ordinary && ordinary.error().code==dynamic::ErrorCode::type_mismatch &&
           ordinary.error().path=="$[\"choice\"][\"marker\"]");
    assert(std::ranges::equal(snapshot.bytes(),modified.bytes()));
    auto conflict=cx::json::parse(R"({"quiet":null,"amount":42})");assert(conflict);
    auto rejected=dynamic::encode(*conflict,*layout,"Choice");
    assert(!rejected && rejected.error().code==dynamic::ErrorCode::conflicting_union);
    std::cout<<"PASS Capnp native union discriminator selection integrated with dynamic encode/decode\n"
             <<"Observed wire_bytes="<<encoded->size()<<" initial_tag=1 changed_tag=0 changed_bytes="<<changed
             <<" preserved_fields=2 field_errors=2 conflicting_union_errors=1 default_value=42\n";
}
