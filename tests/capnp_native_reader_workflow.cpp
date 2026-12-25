// SPDX-License-Identifier: Apache-2.0
#include <cx/model/capnp.hpp>
#include <algorithm>
#include <array>
#include <cassert>
#include <iostream>

namespace wire=cx::model::capnp;
int main() {
    std::size_t total_bytes=0, single_segments=0,multi_segments=0;
    unsigned relative_targets=0,far_targets=0,read_values=0,budget_errors=0,position_errors=0;
    constexpr std::array payload{std::byte{0},std::byte{255},std::byte{7}};
    for(std::size_t preferred:{1024,4}) {
        wire::Builder builder({},preferred);
        auto root=builder.root().init_struct({2,3}); assert(root);
        assert(root->set_scalar<std::uint32_t>(0,42,7));
        assert(root->set_scalar<double>(64,3.5,1.25));
        auto p0=root->pointer(0),p1=root->pointer(1),p2=root->pointer(2);
        assert(p0&&p1&&p2&&p0->set_text("native")&&p1->set_data(payload));
        auto rows=p2->init_struct_list({1,1},2); assert(rows);
        for(unsigned i=0;i<2;++i) {
            auto item=rows->structure(i); assert(item&&item->set_scalar<std::uint64_t>(0,100+i));
            auto label=item->pointer(0); assert(label&&label->set_text(i?"two":"one"));
        }
        auto frame=builder.finish(); assert(frame);
        auto reader=wire::Reader::parse(*frame); assert(reader);
        assert(reader->consumed_bytes()==frame->size()&&reader->segment_count()==builder.segment_count());
        total_bytes+=reader->consumed_bytes();
        if(preferred==1024) {single_segments=reader->segment_count(); assert(single_segments==1);}
        else {multi_segments=reader->segment_count(); assert(multi_segments>1);}
        auto value=reader->root().as_struct(); assert(value);
        assert(value->scalar<std::uint32_t>(0).value()==(42U^7U));
        assert(value->scalar<std::uint32_t>(0,7).value()==42&&value->scalar<double>(64,1.25).value()==3.5);
        assert(value->pointer(0).text().value()=="native");
        auto data=value->pointer(1).data(); assert(data&&std::equal(data->begin(),data->end(),payload.begin(),payload.end()));
        auto list=value->pointer(2).as_list(); assert(list&&list->size()==2&&list->element_size()==wire::ElementSize::composite);
        assert((list->structure_layout()==wire::StructLayout{1,1}));
        for(unsigned i=0;i<2;++i) {
            auto row=list->structure(i); assert(row&&row->scalar<std::uint64_t>(0).value()==100+i);
            assert(row->pointer(0).text().value()==(i?"two":"one")); read_values+=2;
        }
        read_values+=4; // two root scalars, text and Data.
        const auto from=value->pointer(2).position(),to=list->position();
        if(from.segment==to.segment) ++relative_targets;
        else ++far_targets;
        auto out=list->structure(2);
        assert(!out&&out.error().kind==wire::ErrorCode::out_of_bounds&&out.error().position==to);
        ++position_errors;
        // A valid message exceeding an intentionally lower caller budget.
        wire::Limits lower; lower.max_list_elements=1;
        auto bounded=wire::Reader::parse(*frame,lower); assert(bounded);
        auto bounded_root=bounded->root().as_struct(); assert(bounded_root);
        auto too_many=bounded_root->pointer(2).as_list();
        assert(!too_many&&too_many.error().kind==wire::ErrorCode::limit);
        ++budget_errors;
    }
    assert(relative_targets==1&&far_targets==1&&read_values==16&&budget_errors==2&&position_errors==2);
    std::cout<<"PASS native Reader ordinary segment/frame and value workflow\n"
             <<"Observed total_bytes="<<total_bytes<<" single_segments="<<single_segments<<" multi_segments="<<multi_segments
             <<" relative_targets="<<relative_targets<<" far_targets="<<far_targets<<" read_values="<<read_values
             <<" budget_errors="<<budget_errors<<" position_errors="<<position_errors<<"\n";
}
