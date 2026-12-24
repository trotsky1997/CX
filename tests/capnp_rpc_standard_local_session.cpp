// SPDX-License-Identifier: Apache-2.0
#include <cx/model/capnp_rpc_standard_local_session.hpp>

#include <cassert>
#include <memory>
#include <stop_token>
#include <utility>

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
    unsigned calls = 0;
    std::expected<cx::Buffer, rpc::Error> call(std::uint64_t interface_id, std::uint16_t method,
            cx::Bytes parameters, std::stop_token stop) override {
        if (stop.stop_requested())
            return std::unexpected(rpc::Error{rpc::ErrorCode::cancelled, "Canceled"});
        if (interface_id != 7 || method != 1)
            return std::unexpected(rpc::Error{rpc::ErrorCode::unsupported_method, "Unknown method"});
        auto request = bind::decode_model<Number>(parameters);
        if (!request) return std::unexpected(rpc::Error{rpc::ErrorCode::failed, "Invalid request"});
        ++calls;
        auto response = bind::encode_model(Number{request->value + 1});
        if (!response) return std::unexpected(rpc::Error{rpc::ErrorCode::failed, "Encoding failed"});
        return std::move(*response);
    }
};

void local_typed_calls() {
    rpc::CapabilityTable table(4);
    auto service = std::make_shared<Increment>();
    auto id = table.insert(service);
    assert(id);
    standard::StandardLocalSession session(table, *id);
    auto& client = session.client();
    auto bootstrap = client.bootstrap();
    assert(bootstrap);
    assert(session.queued() == 1);
    auto zero = session.pump(0);
    assert(zero && *zero == 0 && session.queued() == 1);
    auto first = session.pump(1);
    assert(first && *first == 1);
    assert(client.state() == standard::StandardClient::State::bootstrapping);
    auto rest = session.pump(16);
    assert(rest && *rest == 2);
    assert(client.state() == standard::StandardClient::State::ready);

    standard::TypedStandardClient<Number, Number> typed(client,
        [](standard::Payload payload) -> standard::ClientResult<Number> {
            auto decoded = bind::decode_model<Number>(payload.content.bytes());
            if (!decoded) return std::unexpected(standard::ClientError{
                standard::ClientErrorCode::encoding, "Invalid response"});
            return *decoded;
        });
    auto question = typed.submit(7, 1, Number{41});
    assert(question);
    auto pending = typed.consume(*question);
    assert(!pending && pending.error().code == standard::ClientErrorCode::not_ready);
    std::stop_source stop;
    stop.request_stop();
    auto stopped = session.pump(16, stop.get_token());
    assert(!stopped && stopped.error().code == standard::ClientErrorCode::canceled);
    assert(session.queued() == 1 && service->calls == 0);
    auto delivered = session.pump(16);
    assert(delivered && *delivered == 2);
    auto answer = typed.consume(*question);
    assert(answer && answer->value == 42 && service->calls == 1);
    auto finish = session.pump(16);
    assert(finish);

    auto wrong = typed.submit(7, 2, Number{1});
    assert(wrong);
    auto processed = session.pump(16);
    assert(processed);
    auto rejected = typed.consume(*wrong);
    assert(!rejected && rejected.error().code == standard::ClientErrorCode::remote);
    auto cleaned = session.pump(16);
    assert(cleaned);
    session.close();
    assert(session.closed() && session.queued() == 0);
    assert(table.resolve(*id));
    auto closed = session.pump(1);
    assert(!closed && closed.error().code == standard::ClientErrorCode::closed);
}

void cancel_pending() {
    rpc::CapabilityTable table(2);
    auto service = std::make_shared<Increment>();
    auto id = table.insert(service);
    assert(id);
    standard::StandardLocalSession session(table, *id);
    auto boot = session.client().bootstrap();
    assert(boot);
    auto ready = session.pump(16);
    assert(ready);
    auto bytes = bind::encode_model(Number{3});
    assert(bytes);
    standard::Payload payload;
    payload.content = std::move(*bytes);
    auto question = session.client().submit(7, 1, std::move(payload));
    assert(question);
    auto canceled = session.client().cancel(*question);
    assert(canceled);
    auto drained = session.pump(16);
    assert(drained);
    auto result = session.client().consume(*question);
    assert(!result);
    session.close();
    assert(table.resolve(*id));
}

void bounded_transport() {
    rpc::CapabilityTable table(2);
    auto id = table.insert(std::make_shared<Increment>());
    assert(id);
    standard::StandardLocalSession::Limits limits;
    limits.max_queued_bytes = 0;
    standard::StandardLocalSession session(table, *id, limits);
    auto boot = session.client().bootstrap();
    assert(!boot);
    auto pumped = session.pump(1);
    assert(!pumped && pumped.error().code == standard::ClientErrorCode::transport);
    assert(session.closed() && session.queued() == 0);
    assert(table.resolve(*id));
}
}

int main() {
    local_typed_calls();
    cancel_pending();
    bounded_transport();
}
