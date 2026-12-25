// SPDX-License-Identifier: Apache-2.0
#include <cx/model/capnp.hpp>
#include <cassert>
#include <iostream>
int main() {
    namespace wire=cx::model::capnp::impl;
    wire::Builder b;
    auto root=b.root();
    assert(root.set_capability_index(42));
    auto encoded=b.finish();assert(encoded);
    auto reader=wire::Reader::parse(*encoded);assert(reader);
    auto index=reader->root().capability_index();
    assert(index&&*index==42);
    auto ordinary=reader->root().as_struct();
    assert(!ordinary&&ordinary.error().kind==wire::ErrorCode::unsupported_capability);
    auto ordinary_list=reader->root().as_list();
    assert(!ordinary_list&&ordinary_list.error().kind==wire::ErrorCode::unsupported_capability);
    assert(root.clear());auto cleared=b.finish();assert(cleared);
    auto null_reader=wire::Reader::parse(*cleared);assert(null_reader);
    auto null_cap=null_reader->root().capability_index();
    assert(!null_cap&&null_cap.error().kind==wire::ErrorCode::wrong_kind);
    auto copy=cx::Buffer::copy(encoded->bytes());
    assert(copy.size()>9);
    copy.bytes()[9]=std::byte{1};
    auto invalid=wire::Reader::parse(copy);
    assert(invalid);
    auto reserved=invalid->root().capability_index();
    assert(!reserved&&reserved.error().kind==wire::ErrorCode::invalid_pointer);
    // A capability index denotes an explicit payload-table slot, not a data object.
    wire::PointerBuilder expired;
    auto nested=[&]{
        wire::Builder arena;
        auto object=arena.root().init_struct({1,2});assert(object);
        assert(object->set_scalar<std::uint32_t>(0,17));
        auto field=object->pointer(0),list_field=object->pointer(1);assert(field&&list_field);
        assert(field->set_capability_index(7));
        expired=*field;
        auto beyond=object->pointer(2);
        assert(!beyond&&beyond.error().kind==wire::ErrorCode::out_of_bounds);
        auto list=list_field->init_list(wire::ElementSize::pointer,1);assert(list);
        auto item=list->pointer(0);assert(item&&item->set_capability_index(9));
        assert(!list->pointer(1));
        auto result=arena.finish();assert(result);
        return std::move(*result);
    }();
    auto expired_write=expired.set_capability_index(10);
    assert(!expired_write&&expired_write.error().kind==wire::ErrorCode::expired_builder);
    auto nested_reader=wire::Reader::parse(nested);assert(nested_reader);
    auto structure=nested_reader->root().as_struct();assert(structure);
    auto field=structure->pointer(0);
    const auto nested_index=field.capability_index();assert(nested_index&&*nested_index==7);
    auto rejected_struct=field.as_struct();
    assert(!rejected_struct&&rejected_struct.error().kind==wire::ErrorCode::unsupported_capability);
    const auto list=structure->pointer(1).as_list();assert(list&&list->size()==1);
    auto item=list->pointer(0);assert(item);
    auto list_index=item->capability_index();assert(list_index&&*list_index==9);
    auto rejected_list=item->as_list();
    assert(!rejected_list&&rejected_list.error().kind==wire::ErrorCode::unsupported_capability);
    auto scalar=structure->scalar<std::uint32_t>(0);assert(scalar&&*scalar==17);
    assert(reader->root().capability_index().value()==42);
    std::cout<<"PASS native capability-index pointer and data-codec boundary\n"
             <<"Observed root_index="<<*index<<" field_index="<<*nested_index<<" list_index="<<*list_index
             <<" ordinary_data_rejections=4 null_error=1 reserved_error=1 arena_bounds=2 expired_builder=1"
             <<" scalar="<<*scalar<<" original_bytes="<<encoded->size()<<" nested_bytes="<<nested.size()
             <<" owning_snapshots=2\n";
}
