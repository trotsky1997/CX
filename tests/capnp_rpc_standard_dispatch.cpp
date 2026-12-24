// SPDX-License-Identifier: Apache-2.0
#include <cx/model/capnp_rpc_standard_client.hpp>
#include <cx/model/capnp_rpc_standard_dispatch.hpp>
#include <cassert>
#include <deque>
#include <memory>

namespace capnp = cx::model::capnp;
namespace bind = capnp::binding_impl;
namespace rpc = capnp::rpc;
namespace standard = rpc::standard;

namespace {
struct Number {
    std::uint32_t value = 0;
    static constexpr auto cx_capnp() {
        return bind::wire_schema(capnp::impl::StructLayout{1, 0},
            bind::scalar_field<&Number::value>(0, 0, cx::model::field<&Number::value>("value")));
    }
};
class Increment final : public rpc::Capability {
public:
    int calls = 0;
    std::expected<cx::Buffer, rpc::Error> call(std::uint64_t interface_id, std::uint16_t method,
            cx::Bytes parameters, std::stop_token) override {
        if (interface_id != 7 || method != 1)
            return std::unexpected(rpc::Error{rpc::ErrorCode::unsupported_method, "Unknown method"});
        auto number = bind::decode_model<Number>(parameters);
        if (!number) return std::unexpected(rpc::Error{rpc::ErrorCode::failed, "Invalid request"});
        ++calls;
        auto response = bind::encode_model(Number{number->value + 1});
        if (!response) return std::unexpected(rpc::Error{rpc::ErrorCode::failed, "Encoding failed"});
        return std::move(*response);
    }
};
using Queue = std::deque<cx::Buffer>;
bool enqueue(Queue& queue, const standard::Message& message) {
    auto bytes = standard::encode_message(message);
    if (!bytes) return false;
    queue.push_back(std::move(*bytes));
    return true;
}
template<class Peer>
void drain(Queue& queue, Peer& peer) {
    while (!queue.empty()) {
        auto bytes = std::move(queue.front());
        queue.pop_front();
        auto message = standard::decode_message(bytes.bytes());
        assert(message);
        auto received = peer.receive(std::move(*message));
        assert(received);
    }
}
standard::Payload number_payload(std::uint32_t value) {
    auto bytes = bind::encode_model(Number{value});
    assert(bytes);
    standard::Payload payload;
    payload.content = std::move(*bytes);
    return payload;
}

void typed_calls() {
    rpc::CapabilityTable table(4);
    auto capability = std::make_shared<Increment>();
    auto registered = table.insert(capability);
    assert(registered);
    Queue client_to_server, server_to_client;
    standard::StandardServer server(table, *registered,
        [&](const auto& message) { return enqueue(server_to_client, message); });
    standard::StandardClient client(
        [&](const auto& message) { return enqueue(client_to_server, message); });

    assert(client.bootstrap());
    drain(client_to_server, server);
    assert(server.pending() == 1 && server.exports() == 1);
    drain(server_to_client, client);
    drain(client_to_server, server);
    assert(server.pending() == 0 && server.exports() == 1);

    auto question = client.submit(7, 1, number_payload(41));
    assert(question);
    drain(client_to_server, server);
    drain(server_to_client, client);
    auto answer = client.consume(*question);
    assert(answer);
    auto number = bind::decode_model<Number>(answer->content.bytes());
    assert(number && number->value == 42 && capability->calls == 1);
    drain(client_to_server, server);

    auto wrong = client.submit(7, 2, number_payload(1));
    assert(wrong);
    drain(client_to_server, server);
    drain(server_to_client, client);
    auto error = client.consume(*wrong);
    assert(!error && error.error().code == standard::ClientErrorCode::remote);
    drain(client_to_server, server);
    assert(server.pending() == 0);

    client.close();
    drain(client_to_server, server);
    assert(server.exports() == 0);
    server.close();
    assert(table.resolve(*registered));
}

void bootstrap_answer_target() {
    rpc::CapabilityTable table(2);
    auto registered = table.insert(std::make_shared<Increment>());
    assert(registered);
    Queue outgoing;
    standard::StandardServer server(table, *registered,
        [&](const auto& message) { return enqueue(outgoing, message); });
    assert(server.receive(standard::Message{standard::Bootstrap{5}}));
    standard::Call call;
    call.question = 6;
    call.target = {standard::TargetKind::promised_answer, 5, {}};
    call.interface_id = 7;
    call.method_id = 1;
    call.parameters = number_payload(2);
    assert(server.receive(standard::Message{std::move(call)}));
    auto bootstrap = standard::decode_message(outgoing.front().bytes());
    assert(bootstrap && std::get<standard::Return>(*bootstrap).results.content_is_capability);
    outgoing.pop_front();
    auto result = standard::decode_message(outgoing.front().bytes());
    assert(result);
    const auto& returned = std::get<standard::Return>(*result);
    auto number = bind::decode_model<Number>(returned.results.content.bytes());
    assert(number && number->value == 3);
    assert(server.receive(standard::Message{standard::Finish{6, true}}));
    assert(server.receive(standard::Message{standard::Finish{5, true}}));
    assert(server.pending() == 0 && server.exports() == 0);
}
}

int main() {
    typed_calls();
    bootstrap_answer_target();
}
