// SPDX-License-Identifier: Apache-2.0
#include <cx/model.hpp>
#include <cx/model/capnp_model_aliases.hpp>
#include <cassert>
#include <iostream>
namespace schema=cx::model::capnp::schema;
namespace wire=cx::model::capnp::impl;
namespace dynamic=cx::model::capnp::dynamic;
struct Entry {
    std::uint32_t number=0;
    std::string label;
    static constexpr auto cx_fields() {
        return std::tuple{cx::model::field<&Entry::number>("number").range(1,100),
            cx::model::field<&Entry::label>("label")};
    }
};
int main() {
    constexpr std::uint64_t id=0xabcdef1234567890ULL;
    auto binding=schema::bind_model_fields<Entry>({"Entry",id},
        schema::field_options<&Entry::number>(0),schema::field_options<&Entry::label>(1));
    assert(binding);
    std::size_t bytes=0,frames=0,partial=0,errors=0,finished=0,drained=0;
    for(bool packed:{false,true}) {
        auto first=schema::encode_typed_model(Entry{1,"first"},*binding);
        auto last=schema::encode_typed_model(Entry{3,"last"},*binding);
        auto json=cx::json::parse(R"({"number":0,"label":"model rejection"})");
        assert(json);
        auto bad=schema::encode_model_with_aliases(*json,*binding);
        assert(first && last && bad);
        if(packed) {
            auto a=wire::pack(first->bytes()),b=wire::pack(bad->bytes()),c=wire::pack(last->bytes());
            assert(a && b && c);
            first=std::move(*a); bad=std::move(*b); last=std::move(*c);
        }
        schema::TypedModelSequence<Entry> sequence(*binding,packed);
        assert(sequence.feed(first->bytes().first(1)));
        auto pending=sequence.next();
        assert(pending && !*pending && sequence.buffered_bytes()>0); ++partial;
        assert(sequence.feed(first->bytes().subspan(1)));
        auto one=sequence.next();
        assert(one && *one && (*one)->label=="first"); ++frames;
        std::vector<std::byte> remaining;
        remaining.insert(remaining.end(),bad->bytes().begin(),bad->bytes().end());
        remaining.insert(remaining.end(),last->bytes().begin(),last->bytes().end());
        assert(sequence.feed(remaining));
        auto rejected=sequence.next();
        assert(!rejected && std::holds_alternative<cx::model::validation_error>(rejected.error()));
        const auto& issues=std::get<cx::model::validation_error>(rejected.error()).errors;
        assert(issues.size()==1 && std::get<std::string>(issues[0].loc[0])=="number"); ++errors;
        auto three=sequence.next();
        assert(three && *three && (*three)->number==3 && (*three)->label=="last"); ++frames;
        assert((*one)->number==1 && (*one)->label=="first");
        assert(sequence.finish_input()); ++finished;
        auto end=sequence.next();
        assert(end && !*end && sequence.buffered_bytes()==0); ++drained;
        auto post_finish=sequence.feed(first->bytes());
        assert(!post_finish && std::holds_alternative<dynamic::Error>(post_finish.error()));
        const auto& wire_error=std::get<dynamic::Error>(post_finish.error());
        assert(wire_error.wire_code==wire::ErrorCode::stream_finished);
        bytes+=first->bytes().size()+remaining.size();
    }
    assert(frames==4 && partial==2 && errors==2 && finished==2 && drained==2);
    std::cout<<"PASS Capnp owning typed incremental packed/unpacked sequence\n"
             <<"Observed transport_bytes="<<bytes<<" decoded_frames="<<frames<<" partial_waits="<<partial
             <<" model_errors="<<errors<<" finished="<<finished<<" buffers_drained="<<drained
             <<" post_finish_errors=2\n";
}
