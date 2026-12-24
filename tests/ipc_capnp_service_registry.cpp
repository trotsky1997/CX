// SPDX-License-Identifier: Apache-2.0
#include <cx/ipc/capnp_service_registry.hpp>
#include <cx/model/capnp_service_binding.hpp>

#include <cassert>
#include <expected>
#include <memory>
#include <stop_token>
#include <string>
#include <type_traits>
#include <utility>
#include <variant>

namespace binding = ::cx::model::capnp::binding_impl;
namespace rpc = ::cx::model::capnp::rpc;
namespace ipc = ::cx::ipc;

namespace {
constexpr std::uint64_t first_interface = 0x8f34'2d11'0000'0001ULL;
constexpr std::uint64_t second_interface = 0x8f34'2d11'0000'0002ULL;

struct Request {
    std::string text;
    static constexpr auto cx_capnp() {
        return binding::wire_schema(::cx::model::capnp::impl::StructLayout{0, 1},
            binding::pointer_field<&Request::text>(0, 0, ::cx::model::field<&Request::text>("text")));
    }
};
struct Response {
    std::string text;
    static constexpr auto cx_capnp() {
        return binding::wire_schema(::cx::model::capnp::impl::StructLayout{0, 1},
            binding::pointer_field<&Response::text>(0, 0, ::cx::model::field<&Response::text>("text")));
    }
};

void expect_registry_fault(const auto& result, ipc::RegistryFault fault, ipc::CapnpMethodId method) {
    assert(!result);
    const auto* diagnostic = std::get_if<ipc::RegistryDiagnostic>(&result.error());
    assert(diagnostic && diagnostic->fault == fault && diagnostic->method == method);
}

void expect_reply(const ipc::RegistryResult<ipc::Frame>& result, std::uint64_t id,
                  const std::string& text) {
    assert(result);
    auto encoded = ipc::encode_frame(*result);
    assert(encoded);
    ipc::FrameDecoder decoder;
    auto frames = decoder.push(encoded->bytes());
    assert(frames && frames->size() == 1);
    auto finished = decoder.finish();
    assert(finished);
    auto payload = ipc::accept_capnp_response(std::move(frames->front()), id);
    assert(payload);
    auto response = binding::decode_model<Response>(payload->bytes());
    assert(response && response->text == text);
}
} // namespace

int main() {
    rpc::CapabilityTable table{3};
    int first_calls = 0;
    int other_method_calls = 0;
    int second_calls = 0;
    auto first = rpc::register_service(table,
        rpc::make_service_method<first_interface, 0, Request, Response>(
            [&first_calls](Request request, std::stop_token) -> std::expected<Response, rpc::Error> {
                ++first_calls;
                return Response{"first:" + request.text};
            }));
    auto other_method = rpc::register_service(table,
        rpc::make_service_method<first_interface, 1, Request, Response>(
            [&other_method_calls](Request request, std::stop_token) -> std::expected<Response, rpc::Error> {
                ++other_method_calls;
                return Response{"other:" + request.text};
            }));
    auto second = rpc::register_service(table,
        rpc::make_service_method<second_interface, 0, Request, Response>(
            [&second_calls](Request request, std::stop_token) -> std::expected<Response, rpc::Error> {
                ++second_calls;
                return Response{"second:" + request.text};
            }));
    assert(first && other_method && second);

    using Handle = std::remove_cvref_t<decltype(*first)>;
    auto first_owner = std::make_shared<Handle>(std::move(*first));
    auto other_owner = std::make_shared<Handle>(std::move(*other_method));
    auto second_owner = std::make_shared<Handle>(std::move(*second));
    std::weak_ptr<Handle> first_lifetime = first_owner;
    std::weak_ptr<Handle> other_lifetime = other_owner;
    std::weak_ptr<Handle> second_lifetime = second_owner;
    rpc::LocalDispatcher dispatcher{table};
    ipc::CapnpServiceRegistry registry{dispatcher, 3};
    const ipc::CapnpMethodId a{first_interface, 0};
    const ipc::CapnpMethodId b{first_interface, 1};
    const ipc::CapnpMethodId c{second_interface, 0};
    auto added_a = registry.add({first_owner->id(), a.interface_id, a.method_id}, first_owner);
    auto added_b = registry.add({other_owner->id(), b.interface_id, b.method_id}, other_owner);
    auto added_c = registry.add({second_owner->id(), c.interface_id, c.method_id}, second_owner);
    assert(added_a && added_b && added_c && registry.size() == 3);
    expect_registry_fault(registry.add({second_owner->id(), a.interface_id, a.method_id}, second_owner),
                          ipc::RegistryFault::duplicate, a);
    const ipc::CapnpMethodId unknown{second_interface, 9};
    expect_registry_fault(registry.add({second_owner->id(), unknown.interface_id, unknown.method_id}, second_owner),
                          ipc::RegistryFault::limit, unknown);
    first_owner.reset();
    other_owner.reset();
    second_owner.reset();
    assert(!first_lifetime.expired() && !other_lifetime.expired() && !second_lifetime.expired());

    auto payload = binding::encode_model(Request{"hello"});
    assert(payload);
    ipc::Frame request{ipc::FrameKind::request, ipc::PayloadFormat::capnp, 42, std::move(*payload)};
    expect_reply(registry.dispatch(request, a), 42, "first:hello");
    expect_reply(registry.dispatch(request, b), 42, "other:hello");
    expect_reply(registry.dispatch(request, c), 42, "second:hello");
    expect_registry_fault(registry.dispatch(request, unknown), ipc::RegistryFault::missing, unknown);
    const ipc::CapnpMethodId missing_interface{0, 0};
    expect_registry_fault(registry.dispatch(request, missing_interface), ipc::RegistryFault::missing, missing_interface);
    std::stop_source cancelled;
    cancelled.request_stop();
    auto stopped = registry.dispatch(request, a, {}, cancelled.get_token());
    assert(!stopped);
    const auto* service_error = std::get_if<ipc::ServiceError>(&stopped.error());
    assert(service_error);
    const auto* fault = std::get_if<ipc::ServiceFault>(service_error);
    assert(fault && *fault == ipc::ServiceFault::cancelled);
    assert(first_calls == 1 && other_method_calls == 1 && second_calls == 1);

    auto removed = registry.remove(a);
    assert(removed && first_lifetime.expired() && registry.size() == 2);
    expect_registry_fault(registry.remove(a), ipc::RegistryFault::missing, a);
    expect_registry_fault(registry.dispatch(request, a), ipc::RegistryFault::missing, a);
    registry.clear();
    assert(registry.size() == 0 && other_lifetime.expired() && second_lifetime.expired());
    return 0;
}
