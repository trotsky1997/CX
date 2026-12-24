// SPDX-License-Identifier: Apache-2.0
#include <cx/ipc/capnp_service.hpp>
#include <cx/model/capnp_service_binding.hpp>
#include <cassert>
#include <expected>
#include <stop_token>
#include <string>
#include <utility>

namespace binding = ::cx::model::capnp::binding_impl;
namespace rpc = ::cx::model::capnp::rpc;
namespace ipc = ::cx::ipc;

namespace {
constexpr std::uint64_t interface_id = 0x8f34'2d11'0000'0001ULL;
constexpr std::uint16_t method_id = 0;

struct Request {
    std::string name;
    static constexpr auto cx_capnp() {
        return binding::wire_schema(::cx::model::capnp::impl::StructLayout{0, 1},
            binding::pointer_field<&Request::name>(0, 0, ::cx::model::field<&Request::name>("name")));
    }
};
struct Response {
    std::string message;
    static constexpr auto cx_capnp() {
        return binding::wire_schema(::cx::model::capnp::impl::StructLayout{0, 1},
            binding::pointer_field<&Response::message>(0, 0, ::cx::model::field<&Response::message>("message")));
    }
};

ipc::Frame roundtrip(const ipc::Frame& frame) {
    auto wire = ipc::encode_frame(frame);
    assert(wire);
    ipc::FrameDecoder decoder;
    const auto bytes = wire->bytes();
    auto first = decoder.push(bytes.first(7));
    assert(first && first->empty());
    auto rest = decoder.push(bytes.subspan(7));
    assert(rest && rest->size() == 1);
    auto finished = decoder.finish();
    assert(finished);
    return std::move(rest->front());
}

void expect_fault(const auto& result, ipc::ServiceFault fault) {
    assert(!result);
    const auto* actual = std::get_if<ipc::ServiceFault>(&result.error());
    assert(actual && *actual == fault);
}
} // namespace

int main() {
    rpc::CapabilityTable table{1};
    int calls = 0;
    auto method = rpc::make_service_method<interface_id, method_id, Request, Response>(
        [&calls](Request request, std::stop_token) -> std::expected<Response, rpc::Error> {
            ++calls;
            return Response{"Hello, " + request.name + "!"};
        });
    auto capability = rpc::register_service(table, std::move(method));
    assert(capability);
    rpc::LocalDispatcher dispatcher{table};
    ipc::CapnpServiceBinding target{capability->id(), interface_id, method_id};

    auto encoded = binding::encode_model(Request{"developer"});
    assert(encoded);
    ipc::Frame request{ipc::FrameKind::request, ipc::PayloadFormat::capnp, 42, std::move(*encoded)};
    auto incoming = roundtrip(request);
    auto reply = ipc::dispatch_capnp_frame(incoming, dispatcher, target);
    assert(reply && calls == 1);
    auto response = ipc::accept_capnp_response(roundtrip(*reply), 42);
    assert(response);
    auto decoded = binding::decode_model<Response>(response->bytes());
    assert(decoded && decoded->message == "Hello, developer!");

    incoming.kind = ipc::FrameKind::notification;
    expect_fault(ipc::dispatch_capnp_frame(incoming, dispatcher, target), ipc::ServiceFault::wrong_kind);
    incoming.kind = ipc::FrameKind::request;
    incoming.format = ipc::PayloadFormat::json;
    expect_fault(ipc::dispatch_capnp_frame(incoming, dispatcher, target), ipc::ServiceFault::wrong_format);
    expect_fault(ipc::accept_capnp_response(roundtrip(*reply), 43), ipc::ServiceFault::wrong_id);
    auto wrong = roundtrip(*reply);
    wrong.format = ipc::PayloadFormat::bytes;
    expect_fault(ipc::accept_capnp_response(std::move(wrong), 42), ipc::ServiceFault::wrong_format);
    incoming.format = ipc::PayloadFormat::capnp;
    std::stop_source cancelled;
    cancelled.request_stop();
    expect_fault(ipc::dispatch_capnp_frame(incoming, dispatcher, target, {}, cancelled.get_token()),
                 ipc::ServiceFault::cancelled);
    assert(calls == 1);

    // Invalid budgets are rejected before touching the stream.
    ipc::MessageStream closed{ipc::Connection{}};
    ipc::ServiceOptions options;
    options.timeout = std::chrono::milliseconds{0};
    expect_fault(ipc::serve_capnp_once(closed, dispatcher, target, options), ipc::ServiceFault::invalid_timeout);
    options.timeout = std::chrono::milliseconds{50};
    expect_fault(ipc::call_capnp_once(closed, 42, request.payload.bytes(), options, cancelled.get_token()),
                 ipc::ServiceFault::cancelled);
    auto unavailable = ipc::serve_capnp_once(closed, dispatcher, target, options);
    assert(!unavailable);
    return 0;
}
