// SPDX-License-Identifier: Apache-2.0
#include <cx/http/http2_priority.hpp>

#include <cassert>
#include <cstddef>
#include <cstdint>

using namespace cx::http;

int main() {
    Http2Priority original{3, 1, true, 256};
    auto encoded = encode_http2_priority(original);
    assert(encoded);
    assert(encoded.value().type == http2_priority_frame_type);
    assert(encoded.value().stream_id == 3);
    assert(encoded.value().payload.size() == 5);
    auto decoded = decode_http2_priority(encoded.value());
    assert(decoded);
    assert(decoded.value().stream_id == 3);
    assert(decoded.value().dependency == 1);
    assert(decoded.value().exclusive);
    assert(decoded.value().weight == 256);

    Http2Frame wrong_size;
    wrong_size.type = http2_priority_frame_type;
    wrong_size.stream_id = 3;
    wrong_size.payload.resize(4);
    auto malformed = decode_http2_priority(wrong_size);
    assert(!malformed);
    assert(malformed.error().code == Http2ConnectionErrorCode::frame_size_error);

    Http2Priority self{7, 7, false, 16};
    auto self_encoded = encode_http2_priority(self);
    assert(!self_encoded);
    assert(self_encoded.error().code == Http2ConnectionErrorCode::protocol_error);
    Http2Frame self_frame;
    self_frame.type = http2_priority_frame_type;
    self_frame.stream_id = 7;
    self_frame.payload = {std::byte{0}, std::byte{0}, std::byte{0},
                          std::byte{7}, std::byte{15}};
    auto self_decoded = decode_http2_priority(self_frame);
    assert(!self_decoded);
    assert(self_decoded.error().code == Http2ConnectionErrorCode::protocol_error);

    Http2PriorityTree tree(8);
    assert(tree.reprioritize(Http2Priority{1, 0, false, 32}));
    assert(tree.reprioritize(Http2Priority{2, 1, false, 64}));
    assert(tree.reprioritize(Http2Priority{3, 1, false, 128}));
    auto child = tree.get(2);
    assert(child && child.value().dependency == 1 && child.value().weight == 64);

    // Exclusive reprioritization makes existing children depend on stream 2.
    assert(tree.reprioritize(Http2Priority{2, 1, true, 20}));
    child = tree.get(3);
    assert(child && child.value().dependency == 2);

    // Reprioritizing through a descendant must not leave a cycle.
    assert(tree.reprioritize(Http2Priority{1, 3, false, 10}));
    auto root_child = tree.get(3);
    assert(root_child && root_child.value().dependency == 0);

    tree.remove(2);
    assert(!tree.contains(2));
    assert(tree.contains(3));
    assert(tree.get(3).value().dependency == 0);
    tree.remove(1);
    assert(!tree.contains(1));

    Http2PriorityTree bounded(1);
    assert(bounded.reprioritize(Http2Priority{11, 0, false, 16}));
    auto overflow = bounded.reprioritize(Http2Priority{12, 11, false, 16});
    assert(!overflow);
    assert(overflow.error().code == Http2ConnectionErrorCode::stream_limit);
    assert(bounded.size() == 1);
    return 0;
}
