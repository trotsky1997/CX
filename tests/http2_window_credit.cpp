#include <cx/http/http2_connection.hpp>
#include <cx/http/hpack.hpp>
#include <cassert>
using namespace cx::http;
int main(){
    Http2ConnectionOptions options;options.defer_receive_credit=true;
    Http2Connection connection(options);hpack::Encoder encoder;
    const std::vector<hpack::Field> fields{{":method","POST"},{":scheme","http"},{":path","/"},{":authority","localhost"}};
    auto encoded=encoder.encode(fields);assert(encoded);
    Http2Frame head;head.type=1;head.stream_id=1;head.flags=4;
    for(auto byte:*encoded)head.payload.push_back(static_cast<std::byte>(byte));
    assert(connection.receive(head));(void)connection.take_events();
    Http2Frame data;data.type=0;data.stream_id=1;data.payload={std::byte{1},std::byte{2},std::byte{3}};
    assert(connection.receive(data));assert(connection.take_outbound().empty());
    auto events=connection.take_events();assert(events.size()==1&&events[0].flow_bytes==3);
    assert(!connection.consume(1,4));assert(connection.consume(1,2));
    auto first=connection.take_outbound();assert(first.size()==2&&first[0].type==8&&first[1].stream_id==1);
    assert(connection.consume(1,1));assert(connection.take_outbound().size()==2);
}
