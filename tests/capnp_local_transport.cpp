// SPDX-License-Identifier: Apache-2.0
#include <cx/model/capnp_local_transport.hpp>

#include <cassert>
#include <cstddef>
#include <optional>
#include <utility>

using cx::model::capnp::rpc::ReceiveStatus;
using cx::model::capnp::rpc::SendStatus;

int main() {
    auto [a, b] = cx::model::capnp::rpc::make_local_pair(1, 4);
    auto binary = cx::Buffer::with_size(3);
    binary.bytes()[0] = std::byte{0};
    binary.bytes()[1] = std::byte{0xff};
    binary.bytes()[2] = std::byte{0x41};
    auto sent = a.try_send(std::move(binary));
    assert(sent.status == SendStatus::sent && !sent.rejected);
    assert(a.try_receive().status == ReceiveStatus::empty);
    auto received = b.try_receive();
    assert(received.status == ReceiveStatus::received && received.message);
    assert(received.message->size() == 3);
    assert(received.message->bytes()[0] == std::byte{0});
    assert(received.message->bytes()[1] == std::byte{0xff});
    assert(received.message->bytes()[2] == std::byte{0x41});

    assert(a.try_send(cx::Buffer::with_size(2)).status == SendStatus::sent);
    auto rejected = cx::Buffer::with_size(3);
    rejected.bytes()[0] = std::byte{0x11};
    rejected.bytes()[1] = std::byte{0x22};
    rejected.bytes()[2] = std::byte{0x33};
    auto full = a.try_send(std::move(rejected));
    assert(full.status == SendStatus::full && full.rejected);
    assert(full.rejected->size() == 3 && full.rejected->bytes()[2] == std::byte{0x33});
    assert(b.try_receive().status == ReceiveStatus::received);
    assert(a.try_send(std::move(*full.rejected)).status == SendStatus::sent);
    assert(b.try_receive().status == ReceiveStatus::received);

    assert(a.try_send(cx::Buffer::with_size(1)).status == SendStatus::sent);
    a.close();
    auto drained = b.try_receive();
    assert(drained.status == ReceiveStatus::received && drained.message->size() == 1);
    assert(b.try_receive().status == ReceiveStatus::peer_closed);
    auto after_close = a.try_send(cx::Buffer::with_size(1));
    assert(after_close.status == SendStatus::closed && after_close.rejected);
    auto peer_reject = b.try_send(cx::Buffer::with_size(1));
    assert(peer_reject.status == SendStatus::peer_closed && peer_reject.rejected);
}
