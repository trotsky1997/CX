// SPDX-License-Identifier: Apache-2.0
#include <cx/model/capnp_message_sequence.hpp>
#include <cassert>
#include <iostream>

namespace cap=cx::model::capnp;
int main() {
    cap::Builder builder;
    auto object=builder.root().init_struct({1,0});
    assert(object && object->set_scalar<std::uint64_t>(0,42));
    auto message=builder.finish();
    assert(message);
    std::size_t retained=0,released=0,decoded=0,terminal=0,repeat=0;
    for(bool packed:{false,true}) {
        auto frame=packed?cap::pack(message->bytes()):cap::Result<cx::Buffer>{message->clone()};
        assert(frame);
        std::vector<std::byte> input;
        input.insert(input.end(),frame->bytes().begin(),frame->bytes().end());
        input.insert(input.end(),frame->bytes().begin(),frame->bytes().end());
        for(std::size_t limit:{1,2}) {
            cap::MessageSequence sequence(cx::Buffer::copy(input),packed,{},limit);
            assert(sequence.retained_bytes()==input.size());
            auto first=sequence.next();
            assert(first && *first && sequence.count()==1 && sequence.retained_bytes()>0);
            retained+=sequence.retained_bytes();
            ++decoded;
            auto next=sequence.next();
            if(limit==1) {
                assert(!next && next.error().kind==cap::impl::ErrorCode::limit && sequence.count()==1);
                ++terminal;
                auto again=sequence.next();
                assert(!again && again.error().kind==next.error().kind); ++repeat;
            } else {
                assert(next && *next && sequence.count()==2); ++decoded;
                auto end=sequence.next();
                assert(end && !*end); ++terminal;
                auto again=sequence.next();
                assert(again && !*again); ++repeat;
            }
            assert(sequence.retained_bytes()==0); ++released;
            // Returned frame remains valid after terminal storage release.
            auto reader=cap::Reader::parse(**first);
            assert(reader);
            auto root=reader->root().as_struct();
            assert(root && *root->scalar<std::uint64_t>(0)==42);
        }
    }
    assert(decoded==6 && released==4 && terminal==4 && repeat==4);
    std::cout<<"PASS Capnp owning message sequence terminal storage release\n"
             <<"Observed retained_input_frame_bytes="<<retained<<" terminal_released="<<released
             <<" retained_after_terminal=0 decoded_frames="<<decoded<<" terminal_outcomes="<<terminal
             <<" repeat_outcomes="<<repeat<<" surviving_owned_frames=4\n";
}
