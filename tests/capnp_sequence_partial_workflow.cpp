// SPDX-License-Identifier: Apache-2.0
#include <cx/model/capnp_message_sequence.hpp>
#include <cassert>
#include <iostream>

namespace cap=cx::model::capnp;
static cx::Buffer frame(std::uint64_t value, bool packed) {
    cap::Builder builder;
    auto root=builder.root().init_struct({1,0});
    assert(root && root->set_scalar<std::uint64_t>(0,value));
    auto msg=builder.finish(); assert(msg);
    if(packed) { auto p=cap::pack(msg->bytes()); assert(p); return std::move(*p); }
    return std::move(*msg);
}
static cx::Buffer join(cx::Bytes a,cx::Bytes b) {
    std::vector<std::byte> input(a.begin(),a.end());
    input.insert(input.end(),b.begin(),b.end());
    return cx::Buffer::copy(input);
}
static std::uint64_t value(const cx::Buffer& buffer) {
    auto reader=cap::Reader::parse(buffer); assert(reader);
    auto obj=reader->root().as_struct(); assert(obj);
    auto v=obj->scalar<std::uint64_t>(0); assert(v); return *v;
}
int main() {
    unsigned complete=0, incomplete=0, limited=0, survived=0;
    std::size_t transport_bytes=0;
    for(bool packed:{false,true}) {
        auto first=frame(123,packed), second=frame(456,packed);
        transport_bytes+=first.size()+second.size();
        cx::Buffer owned;
        {
            cap::MessageSequence sequence(join(first.bytes(),second.bytes()),packed,{},2);
            auto a=sequence.next(); auto b=sequence.next(); assert(a&&*a&&b&&*b);
            assert(value(**a)==123 && value(**b)==456 && sequence.count()==2);
            auto end=sequence.next(); assert(end&&!*end&&sequence.retained_bytes()==0);
            complete+=2;
        }
        {
            // Normal interrupted transfer: final message's last byte was never received.
            cap::MessageSequence sequence(join(first.bytes(),second.bytes().first(second.size()-1)),packed);
            auto a=sequence.next(); assert(a&&*a&&sequence.count()==1);
            owned=std::move(**a);
            auto end=sequence.next();
            assert(!end && end.error().kind==(packed?cap::ErrorCode::invalid_packed:cap::ErrorCode::truncated));
            auto repeat=sequence.next();
            assert(!repeat&&repeat.error().kind==end.error().kind&&sequence.count()==1&&sequence.retained_bytes()==0);
            ++incomplete;
        }
        assert(value(owned)==123); ++survived;
        {
            cap::MessageSequence sequence(join(first.bytes(),second.bytes()),packed,{},1);
            auto a=sequence.next(); assert(a&&*a&&value(**a)==123);
            auto end=sequence.next();
            assert(!end&&end.error().kind==cap::ErrorCode::limit&&sequence.count()==1&&sequence.retained_bytes()==0);
            ++limited;
        }
    }
    assert(complete==4&&incomplete==2&&limited==2&&survived==2);
    std::cout<<"PASS owning MessageSequence normal/interrupted/bounded workflow\n"
             <<"Observed complete_frames="<<complete<<" incomplete_final_frames="<<incomplete
             <<" count_limit_outcomes="<<limited<<" frames_surviving_sequence="<<survived
             <<" complete_transport_bytes="<<transport_bytes<<" terminal_retained_bytes=0\n";
}
