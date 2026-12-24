// SPDX-License-Identifier: Apache-2.0
#include <cx/model/capnp_local_rpc.hpp>
#include <cx/model/capnp_service_binding.hpp>

#include <cstdint>
#include <iostream>
#include <memory>
#include <string>
#include <utility>

namespace capnp_rpc = ::cx::model::capnp::rpc;
namespace binding = ::cx::model::capnp::binding_impl;

struct GreetingRequest {
    std::string name;

    static constexpr auto cx_capnp() {
        return binding::wire_schema(
            ::cx::model::capnp::impl::StructLayout{0, 1},
            binding::pointer_field<&GreetingRequest::name>(
                0, 0, ::cx::model::field<&GreetingRequest::name>("name")));
    }
};

struct GreetingResponse {
    std::string message;

    static constexpr auto cx_capnp() {
        return binding::wire_schema(
            ::cx::model::capnp::impl::StructLayout{0, 1},
            binding::pointer_field<&GreetingResponse::message>(
                0, 0, ::cx::model::field<&GreetingResponse::message>("message")));
    }
};

namespace {
constexpr std::uint64_t greeting_interface_id = 0x8f34'2d11'0000'0001ULL;
constexpr std::uint16_t greet_method_id = 0;

int fail(const std::string& message) {
    std::cerr << "error: " << message << '\n';
    return 1;
}
} // namespace

int main() {
    capnp_rpc::CapabilityTable capabilities{8};
    auto service = capnp_rpc::make_service_method<
        greeting_interface_id, greet_method_id, GreetingRequest, GreetingResponse>(
        [](GreetingRequest request, std::stop_token)
            -> std::expected<GreetingResponse, capnp_rpc::Error> {
            if (request.name.empty())
                return std::unexpected(capnp_rpc::Error{
                    capnp_rpc::ErrorCode::failed, "name must not be empty"});
            return GreetingResponse{"Hello, " + request.name + "!"};
        });

    auto capability = capnp_rpc::register_service(capabilities, std::move(service));
    if (!capability) return fail(capability.error().message);

    capnp_rpc::LocalRpcSession session{capabilities};
    auto encoded = binding::encode_model(GreetingRequest{"local developer"});
    if (!encoded) return fail("could not encode greeting request");

    auto question = session.submit(
        capability->id(), greeting_interface_id, greet_method_id, std::move(*encoded));
    if (!question) return fail(question.error().message);

    // LocalRpcSession is caller-pumped: no socket, transport, or background loop.
    while (session.pending() != 0) {
        if (session.pump(1) == 0) return fail("local RPC made no progress");
    }

    auto result = session.consume(*question);
    if (!result) return fail(result.error().message);
    if (!*result) return fail("local greeting call failed");

    auto response = binding::decode_model<GreetingResponse>(result->value().bytes());
    if (!response) return fail("could not decode greeting response");
    std::cout << response->message << '\n';
    return 0;
}
