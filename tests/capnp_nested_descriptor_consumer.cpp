// SPDX-License-Identifier: Apache-2.0
#include "models.hpp"
#include <cassert>
#include <fstream>
#include <iostream>
#include <iterator>
namespace cp=cx::model::capnp;
namespace wire=cx::model::capnp::impl;
int main(int argc,char** argv) {
    assert(argc==2);
    std::ifstream input(argv[1],std::ios::binary);
    assert(input);
    std::string bytes((std::istreambuf_iterator<char>(input)),{});
    auto buffer=cx::Buffer::copy(std::as_bytes(std::span(bytes)));
    auto decoded=cp::decode_model<generated::Parent>(buffer.bytes());
    assert(decoded && decoded->item.count==7 && decoded->item.label=="hello" &&
           decoded->items.size()==2 && decoded->items[0].count==9 && decoded->items[1].label=="two");
    assert(decoded->label=="parent"&&decoded->state==generated::Mode::busy);
    assert(decoded->bytes.size()==2&&decoded->bytes.bytes()[0]==std::byte{0}&&decoded->bytes.bytes()[1]==std::byte{255});
    assert(decoded->cx_which==generated::Parent::Which::note&&decoded->note=="active");
    static_assert(generated::Parent::cx_field_metadata[0].ordinal==0);
    static_assert(generated::Parent::cx_field_metadata[1].ordinal==1);
    static_assert(generated::Child::cx_field_metadata[0].ordinal==0);
    static_assert(generated::Parent::cx_field_metadata[6].ordinal==6);
    auto reencoded=cp::encode_model(*decoded);
    assert(reencoded);
    auto reader=wire::Reader::parse(*reencoded);
    assert(reader);
    auto root=reader->root().as_struct();
    assert(root);
    auto child=root->pointer(0).as_struct();
    assert(child && *child->scalar<std::uint32_t>(0,7)==7 && *child->pointer(0).text()=="hello");
    auto list=root->pointer(1).as_list();
    assert(list && list->element_size()==wire::ElementSize::composite && list->size()==2);
    auto item=list->structure(1);
    assert(item && *item->scalar<std::uint32_t>(0,7)==11 && *item->pointer(0).text()=="two");
    const auto& metadata=generated::Parent::cx_field_metadata;
    assert(root->pointer(metadata[2].slot).text().value()=="parent");
    assert(root->scalar<std::uint16_t>(metadata[3].slot).value()==1);
    auto data=root->pointer(metadata[4].slot).data(); assert(data&&data->size()==2&&(*data)[1]==std::byte{255});
    assert(root->pointer(metadata[6].slot).text().value()=="active");
    std::cout<<"PASS actually compiled generated bound model consumes dynamic frame\n"
             <<"Observed input_wire_bytes="<<buffer.size()<<" generated_wire_bytes="<<reencoded->size()
             <<" child_default=7 composite_entries="<<list->size()<<" metadata_ordinals=4 enum_ordinal=1 data_bytes="<<data->size()<<" active_union_note=1\n";
}
