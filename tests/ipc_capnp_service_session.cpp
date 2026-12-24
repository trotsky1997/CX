// SPDX-License-Identifier: Apache-2.0
#include <cx/ipc/capnp_service_session.hpp>
#include <cx/model/capnp_service_binding.hpp>

#include <cassert>
#include <expected>
#include <memory>
#include <stop_token>
#include <string>
#include <type_traits>
#include <utility>

namespace binding = ::cx::model::capnp::binding_impl;
namespace rpc = ::cx::model::capnp::rpc;
namespace ipc = ::cx::ipc;
namespace {
constexpr std::uint64_t iface = 0x8f34'2d11'0000'0011ULL;
struct Request {
    std::string text;
    static constexpr auto cx_capnp() { return binding::wire_schema(::cx::model::capnp::impl::StructLayout{0, 1},
        binding::pointer_field<&Request::text>(0, 0, ::cx::model::field<&Request::text>("text"))); }
};
struct Response {
    std::string text;
    static constexpr auto cx_capnp() { return binding::wire_schema(::cx::model::capnp::impl::StructLayout{0, 1},
        binding::pointer_field<&Response::text>(0, 0, ::cx::model::field<&Response::text>("text"))); }
};
}
int main() {
    rpc::CapabilityTable table{2};
    int a_calls = 0, b_calls = 0;
    auto a = rpc::register_service(table, rpc::make_service_method<iface, 0, Request, Response>(
        [&a_calls](Request r, std::stop_token) -> std::expected<Response, rpc::Error> { ++a_calls; return Response{"a:" + r.text}; }));
    auto b = rpc::register_service(table, rpc::make_service_method<iface, 1, Request, Response>(
        [&b_calls](Request r, std::stop_token) -> std::expected<Response, rpc::Error> { ++b_calls; return Response{"b:" + r.text}; }));
    assert(a && b);
    using Handle = std::remove_cvref_t<decltype(*a)>;
    auto ah = std::make_shared<Handle>(std::move(*a));
    auto bh = std::make_shared<Handle>(std::move(*b));
    rpc::LocalDispatcher dispatcher{table};
    ipc::CapnpServiceRegistry registry{dispatcher, 2};
    assert(registry.add({ah->id(), iface, 0}, ah));
    assert(registry.add({bh->id(), iface, 1}, bh));

    // Session transport is supplied by the caller; these frame fixtures exercise
    // the versioned application envelope and preserve the CXIP correlation ID.
    auto encoded = binding::encode_model(Request{"hello"});
    assert(encoded);
    auto request = registry.dispatch(ipc::Frame{ipc::FrameKind::request, ipc::PayloadFormat::capnp, 71,
        ::cx::Buffer::copy(encoded->bytes())}, {iface, 0});
    assert(request && a_calls == 1);
    auto answer = ipc::accept_capnp_response(std::move(*request), 71);
    assert(answer);
    auto decoded = binding::decode_model<Response>(answer->bytes());
    assert(decoded && decoded->text == "a:hello");

    auto request_b = registry.dispatch(ipc::Frame{ipc::FrameKind::request, ipc::PayloadFormat::capnp, 72,
        ::cx::Buffer::copy(encoded->bytes())}, {iface, 1});
    assert(request_b && b_calls == 1);
    auto answer_b = ipc::accept_capnp_response(std::move(*request_b), 72);
    assert(answer_b);
    auto decoded_b = binding::decode_model<Response>(answer_b->bytes());
    assert(decoded_b && decoded_b->text == "b:hello");

    auto missing = registry.dispatch(ipc::Frame{ipc::FrameKind::request, ipc::PayloadFormat::capnp, 73,
        ::cx::Buffer::copy(encoded->bytes())}, {iface, 9});
    assert(!missing && std::get<ipc::RegistryDiagnostic>(missing.error()).fault == ipc::RegistryFault::missing);
    std::stop_source cancelled;
    cancelled.request_stop();
    auto stopped = registry.dispatch(ipc::Frame{ipc::FrameKind::request, ipc::PayloadFormat::capnp, 74,
        ::cx::Buffer::copy(encoded->bytes())}, {iface, 0}, {}, cancelled.get_token());
    assert(!stopped);
    assert(a_calls == 1 && b_calls == 1);
    return 0;
}
