// SPDX-License-Identifier: Apache-2.0
#include <cx/http/http2_graceful_goaway.hpp>
#include <cx/http/http2_frame.hpp>

#include <cassert>
#include <cstddef>
#include <cstdint>
#include <string>
#include <vector>

using namespace cx::http;

int main() {
    Http2GracefulGoaway drain;
    assert(drain.accept_stream(1));
    assert(drain.accept_stream(3));
    assert(!drain.accept_stream(3));
    assert(!drain.accept_stream(2));

    drain.begin(0x8u, "server draining");
    assert(drain.draining());
    assert(!drain.complete());
    assert(!drain.accept_stream(5));

    auto frames = drain.take_outbound();
    assert(frames.size() == 1);
    const auto& first = frames.front();
    assert(first.type == 0x7);
    assert(first.stream_id == 0);
    assert(first.payload.size() == 8 + std::string("server draining").size());
    assert(std::to_integer<unsigned>(first.payload[0]) == 0);
    assert(std::to_integer<unsigned>(first.payload[1]) == 0);
    assert(std::to_integer<unsigned>(first.payload[2]) == 0);
    assert(std::to_integer<unsigned>(first.payload[3]) == 3);
    assert(std::to_integer<unsigned>(first.payload[7]) == 8);
    const std::string reason(reinterpret_cast<const char*>(first.payload.data() + 8), first.payload.size() - 8);
    assert(reason == "server draining");

    assert(drain.complete_stream(1));
    assert(!drain.complete());
    assert(drain.complete_stream(3));
    assert(drain.complete());
    assert(drain.active_streams() == 0);
    assert(!drain.complete_stream(3));

    frames = drain.take_outbound();
    assert(frames.size() == 1);
    assert(frames.front().type == 0x7);
    assert(frames.front().payload[3] == std::byte{3});
    assert(drain.take_outbound().empty());

    Http2GracefulGoaway empty;
    empty.begin();
    assert(empty.draining());
    assert(empty.complete());
    assert(empty.take_outbound().size() == 2);
}
