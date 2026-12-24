// SPDX-License-Identifier: Apache-2.0
#include <cx/model/capnp.hpp>
#include <cassert>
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
    assert(root.clear());auto cleared=b.finish();assert(cleared);
    auto null_reader=wire::Reader::parse(*cleared);assert(null_reader);
    assert(!null_reader->root().capability_index());
    auto copy=cx::Buffer::copy(encoded->bytes());
    assert(copy.size()>9);
    copy.bytes()[9]=std::byte{1};
    auto invalid=wire::Reader::parse(copy);
    assert(invalid&&!invalid->root().capability_index());
}
