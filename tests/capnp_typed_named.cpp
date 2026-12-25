// SPDX-License-Identifier: Apache-2.0
#include <cx/model.hpp>
#include <cx/model/capnp_model_aliases.hpp>
#include <cassert>
#include <iostream>

namespace schema=cx::model::capnp::schema;
namespace wire=cx::model::capnp::impl;
struct Child {
    std::uint32_t id=0;
    std::string label;
    static constexpr auto cx_fields() {
        return std::tuple{cx::model::field<&Child::id>("id"),cx::model::field<&Child::label>("label")};
    }
};
struct Parent {
    Child item;
    std::vector<Child> children;
    static constexpr auto cx_fields() {
        return std::tuple{cx::model::field<&Parent::item>("item"),cx::model::field<&Parent::children>("children")};
    }
};
int main() {
    constexpr std::uint64_t id=0xabcdef1234567890ULL;
    auto root=schema::describe_model_fields<Parent>({"Parent",id},
        schema::field_model<&Parent::item>(0,{"Child",{}}),
        schema::field_model<&Parent::children>(1,{"List",{{"Child",{}}}}));
    auto child=schema::describe_model_fields<Child>({"Child",id},
        schema::field_options<&Child::id>(0),schema::field_options<&Child::label>(1));
    auto incomplete=schema::bind_model_descriptions(root,{});
    assert(!incomplete && !incomplete.error().empty());
    auto duplicate=schema::bind_model_descriptions(root,{child,child});
    assert(!duplicate && !duplicate.error().empty());
    auto foreign=child;
    foreign.document->file_id=id+1;
    assert(!schema::bind_model_descriptions(root,{foreign}));
    auto binding=schema::bind_model_descriptions(root,{child});
    assert(binding && binding->root=="Parent" && binding->layout.structures.size()==2);
    Parent sample{{7,"one"},{{8,"two"},{9,"three"}}};
    auto encoded=schema::encode_typed_model(sample,*binding);
    assert(encoded);
    auto decoded=schema::decode_typed_model<Parent>(encoded->bytes(),*binding);
    assert(decoded && decoded->item.id==7 && decoded->item.label=="one" &&
           decoded->children.size()==2 && decoded->children[0].id==8 &&
           decoded->children[1].label=="three");
    auto reader=wire::Reader::parse(*encoded);
    assert(reader);
    auto parent=reader->root().as_struct();
    assert(parent);
    auto item=parent->pointer(0).as_struct();
    assert(item && *item->scalar<std::uint32_t>(0)==7 && *item->pointer(0).text()=="one");
    auto children=parent->pointer(1).as_list();
    assert(children && children->element_size()==wire::ElementSize::composite && children->size()==2);
    auto second=children->structure(1);
    assert(second && *second->scalar<std::uint32_t>(0)==9 && *second->pointer(0).text()=="three");
    std::cout<<"PASS Capnp explicit named child struct and struct list typed binding\n"
             <<"Observed wire_bytes="<<encoded->bytes().size()<<" layouts="<<binding->layout.structures.size()
             <<" nested_structs=1 composite_entries="<<children->size()<<" binding_rejections=3\n";
}
