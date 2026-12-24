// SPDX-License-Identifier: Apache-2.0
#include <cx/http/http2_connection.hpp>

#include <cassert>
#include <cstddef>
#include <cstdint>
#include <vector>

using namespace cx::http;

namespace {
Http2Frame frame(std::uint8_t type, std::uint8_t flags, std::uint32_t stream,
                 std::initializer_list<unsigned> payload = {}) {
    Http2Frame f; f.type=type; f.flags=flags; f.stream_id=stream;
    for (auto b:payload) f.payload.push_back(std::byte(b));
    return f;
}
}

int main() {
    Http2Connection c;
    auto settings=frame(4,0,0,{ });
    assert(c.receive(settings));
    auto out=c.take_outbound(); assert(out.size()==1 && out[0].type==4 && out[0].flags==1);

    auto ping=frame(6,0,0,{1,2,3,4,5,6,7,8});
    assert(c.receive(ping)); out=c.take_outbound();
    assert(out.size()==1 && out[0].type==6 && out[0].flags==1 && out[0].payload==ping.payload);

    // HPACK indexed static-table entry 2 is :method GET.
    assert(c.receive(frame(1,4,1,{0x82})));
    auto events=c.take_events();
    assert(events.size()==2 && events[0].type==Http2EventType::headers);
    assert(events[0].stream_id==1 && events[0].headers.size()==1 && events[0].headers[0].name==":method");
    assert(events[1].type==Http2EventType::end_stream);

    assert(c.receive(frame(1,0,3,{0x82})));
    assert(c.receive(frame(9,4,3,{0x84})));
    events=c.take_events();
    assert(events.size()==1 && events[0].type==Http2EventType::headers && events[0].stream_id==3);

    assert(c.receive(frame(0,1,3,{0x61,0x62,0x63})));
    events=c.take_events();
    assert(events.size()==2 && events[0].type==Http2EventType::data && events[0].data.size()==3);
    assert(events[1].type==Http2EventType::end_stream);
    out=c.take_outbound(); assert(out.size()==2 && out[0].type==8 && out[1].type==8);

    assert(c.receive(frame(3,0,3,{0,0,0,8})));
    events=c.take_events(); assert(events.size()==1 && events[0].type==Http2EventType::reset_stream && events[0].error_code==8);

    c.graceful_shutdown(); out=c.take_outbound();
    assert(out.size()==1 && out[0].type==7 && out[0].stream_id==0);
    assert(c.last_client_stream_id()==3);

    Http2Connection bounded(Http2ConnectionOptions{.max_active_streams=1});
    assert(bounded.receive(frame(1,4,1,{0x82})));
    assert(bounded.receive(frame(1,4,3,{0x82})));
    out=bounded.take_outbound(); assert(out.size()==1 && out[0].type==3 && out[0].stream_id==3);
}
