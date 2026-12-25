// SPDX-License-Identifier: Apache-2.0
#include <cx/model/capnp_schema_tools.hpp>
#include <cassert>
#include <iostream>
namespace schema=cx::model::capnp::schema;
namespace dynamic=cx::model::capnp::dynamic;
namespace wire=cx::model::capnp::impl;
int main() {
    std::optional<schema::ListElementDescription> primitive,objects,enumerated;
    std::size_t bytes=0,observed=0;
    {
        auto source=schema::parse(R"(@0xabcdef1234567890;
          struct Item @0xabcdef1234567891 {
            value @0 :UInt32;
            enum State @0xabcdef1234567892 { idle @0; ready @1; }
          }
          struct Root { numbers @0 :List(UInt16); items @1 :List(Item);
            states @2 :List(List(Item.State)); plain @3 :Bool; }
        )");
        assert(source);
        auto layout=schema::layout_document(*source);
        assert(layout);
        const auto* root_layout=&layout->structures.front();
        for(const auto& r:layout->structures)if(r.name=="Root")root_layout=&r;
        assert(root_layout->name=="Root" && root_layout->fields.size()==4);
        auto a=schema::describe_list_element(*layout,root_layout->fields[0]);
        auto b=schema::describe_list_element(*layout,root_layout->fields[1]);
        auto c=schema::describe_list_element(*layout,root_layout->fields[2]);
        assert(a && b && c && !a->declaration_target && a->leaf_kind==schema::WireType::uint16);
        assert(b->declaration_target && b->declaration_target->id==0xabcdef1234567891ULL &&
               b->leaf_kind==schema::WireType::structure);
        assert(c->declaration_target && c->declaration_target->id==0xabcdef1234567892ULL &&
               c->element_type.kind==schema::WireType::list && c->list_depth==2);
        auto nonlist=schema::describe_list_element(*layout,root_layout->fields[3]);
        assert(!nonlist && nonlist.error()==schema::ListElementError::not_a_list);
        auto json=cx::json::parse(R"({"numbers":[1,65535],"items":[{"value":42}],"states":[["idle","ready"]],"plain":true})");
        assert(json);
        auto encoded=dynamic::encode(*json,*layout,"Root");
        assert(encoded);bytes=encoded->size();
        auto reader=wire::Reader::parse(*encoded);
        assert(reader);
        auto root=reader->root().as_struct();
        assert(root);
        auto one=root->pointer(root_layout->fields[0].pointer_index).as_list();
        auto two=root->pointer(root_layout->fields[1].pointer_index).as_list();
        auto three=root->pointer(root_layout->fields[2].pointer_index).as_list();
        assert(one && one->element_size()==wire::ElementSize::two_bytes && one->size()==2 &&
               *one->scalar<std::uint16_t>(1)==65535);++observed;
        assert(two && two->element_size()==wire::ElementSize::composite && two->size()==1);
        auto item=two->structure(0);
        assert(item && *item->scalar<std::uint32_t>(0)==42);++observed;
        assert(three && three->element_size()==wire::ElementSize::pointer && three->size()==1);
        auto inner=three->pointer(0);assert(inner);
        auto enums=inner->as_list();
        assert(enums && enums->element_size()==wire::ElementSize::two_bytes && enums->size()==2 &&
               *enums->scalar<std::uint16_t>(0)==0 && *enums->scalar<std::uint16_t>(1)==1);++observed;
        primitive=std::move(*a);objects=std::move(*b);enumerated=std::move(*c);
    }
    assert(primitive && primitive->list_depth==1 && primitive->element_type.kind==schema::WireType::uint16);
    assert(objects && objects->declaration_target->name=="Item" &&
           objects->declaration_target->id==0xabcdef1234567891ULL);
    assert(enumerated && enumerated->declaration_target->name=="Item.State" &&
           enumerated->declaration_target->id==0xabcdef1234567892ULL &&
           enumerated->element_type.arguments[0].declaration=="Item.State" &&
           enumerated->leaf_kind==schema::WireType::enumeration);
    std::cout<<"PASS Capnp native Schema tools owning list element metadata and real wire lists\n"
             <<"Observed wire_bytes="<<bytes<<" list_representations="<<observed
             <<" owning_descriptions=3 declaration_ids=2 nested_depth="<<enumerated->list_depth
             <<" nonlist_errors=1\n";
}
