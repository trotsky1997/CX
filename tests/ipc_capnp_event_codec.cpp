#include <cx/ipc/capnp_event_codec.hpp>
#include <cassert>
namespace binding=cx::model::capnp::binding_impl;
struct Message {
    std::string text;
    static constexpr auto cx_capnp() {
        return binding::wire_schema(cx::model::capnp::impl::StructLayout{0,1},
            binding::pointer_field<&Message::text>(0,0,cx::model::field<&Message::text>("text")));
    }
};

int main() {
    auto codec=cx::ipc::capnp_event_codec<Message>();
    assert(codec.encoding==cx::ipc::EventEncoding::capnp);
    auto payload=codec.encode(Message{"hello"},1024);
    assert(payload);
    auto decoded=codec.decode(payload->bytes(),1024);
    assert(decoded&&decoded->text=="hello");
    assert(!codec.encode(Message{"hello"},1));
    assert(!codec.decode(payload->bytes(),1));
}
