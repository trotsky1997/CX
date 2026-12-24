#include <cx/ipc/capnp_multiplex.hpp>
#include <cassert>
#include <array>
using namespace cx::ipc;
int main() {
    const std::array<std::byte,3> bytes{std::byte{1},std::byte{0},std::byte{2}};
    CapnpMethodId method{8,3};
    auto encoded=encode_capnp_session_message(method,bytes);
    assert(encoded);
    auto decoded=decode_capnp_session_message(encoded->bytes());
    assert(decoded && decoded->method==method && decoded->payload.size()==bytes.size());
    assert(decoded->payload.bytes()[2]==bytes[2]);
    SessionOptions options;options.max_message_bytes=2;
    assert(!encode_capnp_session_message(method,bytes,options));
    assert(!decode_capnp_session_message(encoded->bytes(),options));
    assert(!encode_capnp_session_message({},bytes));
}
