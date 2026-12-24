// SPDX-License-Identifier: Apache-2.0
#include <cx/model/capnp_service_binding.hpp>

#include <cassert>
#include <cstdint>
#include <expected>
#include <stop_token>

namespace {
struct AddRequest {
    std::uint32_t left = 0;
    std::uint32_t right = 0;

    static constexpr auto cx_capnp() {
        using namespace cx::model::capnp;
        return wire_schema(impl::StructLayout{1, 0},
            scalar_field<&AddRequest::left>(0, 0, cx::model::field<&AddRequest::left>("left")),
            scalar_field<&AddRequest::right>(1, 32, cx::model::field<&AddRequest::right>("right")));
    }
};

struct AddResponse {
    std::uint32_t value = 0;

    static constexpr auto cx_capnp() {
        using namespace cx::model::capnp;
        return wire_schema(impl::StructLayout{1, 0},
            scalar_field<&AddResponse::value>(0, 0, cx::model::field<&AddResponse::value>("value")));
    }
};
} // namespace

int main() {
    using namespace cx::model::capnp;
    using namespace cx::model::capnp::rpc;
    constexpr std::uint64_t interface_id = 0x4358000000000001ULL;
    constexpr std::uint16_t method_id = 7;

    CapabilityTable table(4);
    auto capability = register_service(table,
        make_service_method<interface_id, method_id, AddRequest, AddResponse>(
            [](AddRequest request, std::stop_token) -> std::expected<AddResponse, Error> {
                return AddResponse{request.left + request.right};
            }));
    assert(capability);

    LocalDispatcher dispatcher(table);
    auto request = binding_impl::encode_model(AddRequest{19, 23});
    assert(request);
    auto response = capability->call(dispatcher, interface_id, method_id, request->bytes());
    assert(response);

    auto decoded = binding_impl::decode_model<AddResponse>(response->bytes());
    assert(decoded && decoded->value == 42);
    auto wrong_method = capability->call(dispatcher, interface_id, method_id + 1, request->bytes());
    assert(!wrong_method && wrong_method.error().code == ErrorCode::unsupported_method);

    CapabilityRef copied = *capability;
    assert(copied);
    return 0;
}
