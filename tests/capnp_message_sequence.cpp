// SPDX-License-Identifier: Apache-2.0
#include <cx/model/capnp_message_sequence.hpp>
#include <cassert>
#include <vector>

namespace cap = cx::model::capnp;
int main() {
    cap::Builder builder;
    auto root=builder.root().init_struct({1,0});assert(root);
    assert(root->set_scalar<std::uint64_t>(0,42));
    auto message=builder.finish();assert(message);
    for(bool packed : {false,true}) {
        auto wire=packed?cap::pack(message->bytes()):cap::Result<cx::Buffer>{message->clone()};
        assert(wire);
        std::vector<std::byte> doubled;
        doubled.insert(doubled.end(),wire->bytes().begin(),wire->bytes().end());
        doubled.insert(doubled.end(),wire->bytes().begin(),wire->bytes().end());
        cap::MessageSequence sequence(cx::Buffer::copy(doubled),packed);
        for(int j=0;j<2;++j) {
            auto next=sequence.next();assert(next&&*next);
            auto reader=cap::Reader::parse(**next);assert(reader);
            auto object=reader->root().as_struct();assert(object);
            auto value=object->scalar<std::uint64_t>(0);assert(value&&*value==42);
        }
        auto end=sequence.next();assert(end&&!*end&&sequence.count()==2);
    }
}

