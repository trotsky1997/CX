// SPDX-License-Identifier: Apache-2.0
#include "generated_linked_model.hpp"
#include <cassert>
#include <cstdint>
#include <iostream>

namespace cp=cx::model::capnp;
int main(){
    project::models::Root root;
    root.items.resize(1);
    root.items[0].children.resize(1);
    root.items[0].children[0].value=900;
    root.items[0].inner.value=9;
    root.other.value="imported text";
    root.nested.item.value=42;
    root.state=static_cast<decltype(root.state)>(1);
    auto encoded=cp::encode_model(root);assert(encoded);
    auto reader=cp::Reader::parse(*encoded);assert(reader);
    auto object=reader->root().as_struct();assert(object);
    auto items=object->pointer(0).as_list();assert(items&&items->size()==1&&items->element_size()==cp::ElementSize::composite);
    auto item=items->structure(0);assert(item);
    auto children=item->pointer(0).as_list();assert(children&&children->size()==1);
    auto child=children->structure(0);assert(child&&child->scalar<std::uint64_t>(0).value()==900);
    auto other=object->pointer(1).as_struct();assert(other&&other->pointer(0).text().value()=="imported text");
    auto decoded=cp::decode_model<project::models::Root>(encoded->bytes());assert(decoded);
    const auto bytes=encoded->size();
    encoded->clear();
    assert(decoded->items[0].children[0].value==900&&decoded->items[0].inner.value==9);
    assert(decoded->other.value=="imported text"&&decoded->nested.item.value==42);
    assert(static_cast<std::uint16_t>(decoded->state)==1);
    std::cout<<"PASS actual linked-generated root model consumer\n"
             <<"Observed wire_bytes="<<bytes<<" imported_child=900 imported_inner=9 root_nested=42"
             <<" imported_text="<<decoded->other.value<<" enum_ordinal=1 owning_after_release=1\n";
}
