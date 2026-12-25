// SPDX-License-Identifier: Apache-2.0
#include <cx/model/capnp.hpp>
#include <cassert>
#include <iostream>
namespace cp=cx::model::capnp;
static std::uint64_t read_value(const cx::Buffer& frame) {
    auto reader=cp::Reader::parse(frame); assert(reader);
    auto root=reader->root().as_struct(); assert(root);
    auto value=root->scalar<std::uint64_t>(0); assert(value); return *value;
}
int main() {
    cx::Buffer original,updated,packed;
    cp::PointerBuilder expired;
    std::size_t segments=0;
    {
        cp::Builder owner({},2);
        auto root=owner.root().init_struct({0,1}); assert(root);
        auto pointer=root->pointer(0); assert(pointer);
        auto rows=pointer->init_struct_list({1,0},3); assert(rows);
        auto selected=rows->structure(1); assert(selected);
        auto alias=*selected;
        assert(selected->set_scalar<std::uint64_t>(0,456));
        // Re-root the arena at an inline composite element. Only this selected
        // object is reachable in the resulting message; it is not a shared wire graph.
        assert(owner.root().set(alias));
        auto first=owner.finish(); assert(first); original=std::move(*first);
        segments=owner.segment_count(); assert(segments>1);
        assert(read_value(original)==456);
        assert(alias.set_scalar<std::uint64_t>(0,789));
        auto second=owner.finish(); assert(second); updated=std::move(*second);
        auto compressed=owner.finish_packed(); assert(compressed); packed=std::move(*compressed);
        // The caller cannot reference another Builder's allocation.
        cp::Builder foreign;
        auto rejected=foreign.root().set(alias);
        assert(!rejected&&rejected.error().kind==cp::ErrorCode::foreign_builder);
        expired=owner.root();
    }
    auto no_owner=expired.clear();
    assert(!no_owner&&no_owner.error().kind==cp::ErrorCode::expired_builder);
    auto unpacked=cp::unpack(packed.bytes()); assert(unpacked);
    assert(read_value(original)==456&&read_value(updated)==789&&read_value(*unpacked)==789);
    // Compare the segment table's actual framed count to the Builder's result.
    const auto bytes=updated.bytes(); assert(bytes.size()>=4);
    std::uint32_t count_minus_one=0;
    for(unsigned i=0;i<4;++i) count_minus_one|=std::uint32_t(std::to_integer<unsigned>(bytes[i]))<<(i*8);
    assert(static_cast<std::size_t>(count_minus_one)+1>=segments);
    std::cout<<"PASS owning segmented Builder snapshots and arena handles\n"
             <<"Observed initial_segments="<<segments<<" final_segments="<<count_minus_one+1
             <<" original_bytes="<<original.size()<<" updated_bytes="<<updated.size()<<" packed_bytes="<<packed.size()
             <<" original_value="<<read_value(original)<<" updated_value="<<read_value(updated)
             <<" foreign_errors=1 expired_errors=1 survived_frames=3\n";
}
