// SPDX-License-Identifier: Apache-2.0
#include <cx/model/capnp_service_router.hpp>

#include <cassert>
#include <cstdint>
#include <expected>
#include <memory>
#include <stop_token>
#include <iostream>

namespace {
struct AddRequest {
    std::uint32_t left = 0;
    std::uint32_t right = 0;

    static constexpr auto cx_capnp() {
        using namespace cx::model::capnp;
        return wire_schema(impl::StructLayout{1, 0},
            scalar_field(0, 0, cx::model::field<&AddRequest::left>("left")),
            scalar_field(1, 32, cx::model::field<&AddRequest::right>("right")));
    }
};

struct AddResponse {
    std::uint32_t value = 0;

    static constexpr auto cx_capnp() {
        using namespace cx::model::capnp;
        return wire_schema(impl::StructLayout{1, 0},
            scalar_field(0, 0, cx::model::field<&AddResponse::value>("value")));
    }
};

struct MultiplyResponse {
    std::uint32_t value = 0;

    static constexpr auto cx_capnp() {
        using namespace cx::model::capnp;
        return wire_schema(impl::StructLayout{1, 0},
            scalar_field(0, 0,
                cx::model::field<&MultiplyResponse::value>("value")));
    }
};
} // namespace

int main() {
    using namespace cx::model::capnp;
    using namespace cx::model::capnp::rpc;
    namespace rpc=cx::model::capnp::rpc;
    constexpr std::uint64_t math_interface = 0x4358000000000001ULL;
    constexpr std::uint64_t extended_math_interface = 0x4358000000000002ULL;
    constexpr std::uint16_t shared_ordinal = 7;

    CapabilityTable table(1);
    LocalDispatcher dispatcher(table);
    auto router = std::make_shared<ServiceRouter>(2);

    unsigned sum_calls=0,product_calls=0;
    auto added=router->add<math_interface, shared_ordinal, AddRequest, AddResponse>(
        [&](AddRequest request, std::stop_token) -> std::expected<AddResponse, rpc::Error> {
            ++sum_calls; return AddResponse{request.left + request.right};
        });
    assert(added);
    // The same method ordinal on a distinct interface has an independent route.
    auto added_product=router->add<extended_math_interface, shared_ordinal, AddRequest, MultiplyResponse>(
        [&](AddRequest request, std::stop_token) -> std::expected<MultiplyResponse, rpc::Error> {
            ++product_calls; return MultiplyResponse{request.left * request.right};
        });
    assert(added_product);
    auto duplicate = router->add<math_interface, shared_ordinal, AddRequest, AddResponse>(
        [](AddRequest, std::stop_token) -> std::expected<AddResponse, rpc::Error> {
            return AddResponse{};
        });
    assert(!duplicate && duplicate.error().code == rpc::ErrorCode::invalid_capability);
    auto over_budget = router->add<0x4358000000000003ULL, 8, AddRequest, AddResponse>(
        [](AddRequest, std::stop_token) -> std::expected<AddResponse, rpc::Error> {
            return AddResponse{};
        });
    assert(!over_budget && over_budget.error().code == rpc::ErrorCode::limit);
    auto null_route = router->add(math_interface, 9, std::shared_ptr<Capability>{});
    assert(!null_route && null_route.error().code == rpc::ErrorCode::invalid_capability);

    auto registered = register_service(table, router);
    assert(registered);
    CapabilityRef retained = *registered;
    const auto retained_id=retained.id();
    auto no_room=register_service(table,std::make_shared<ServiceRouter>(0));
    assert(!no_room&&no_room.error().code==rpc::ErrorCode::limit);
    auto request = binding_impl::encode_model(AddRequest{6, 7});
    assert(request);

    auto sum_bytes = retained.call(dispatcher, math_interface, shared_ordinal, request->bytes());
    assert(sum_bytes);
    auto sum = binding_impl::decode_model<AddResponse>(sum_bytes->bytes());
    assert(sum && sum->value == 13);

    auto product_bytes = retained.call(dispatcher, extended_math_interface, shared_ordinal, request->bytes());
    assert(product_bytes);
    auto product = binding_impl::decode_model<MultiplyResponse>(product_bytes->bytes());
    assert(product && product->value == 42);

    auto unsupported = retained.call(dispatcher, math_interface, 99, request->bytes());
    assert(!unsupported && unsupported.error().code == rpc::ErrorCode::unsupported_method);
    assert(router->sealed());
    auto after_seal = router->add<0x4358000000000004ULL, 1, AddRequest, AddResponse>(
        [](AddRequest, std::stop_token) -> std::expected<AddResponse, rpc::Error> {
            return AddResponse{};
        });
    assert(!after_seal && after_seal.error().code == rpc::ErrorCode::closed);

    std::stop_source cancelled;
    cancelled.request_stop();
    auto cancelled_call = retained.call(
        dispatcher, math_interface, shared_ordinal, request->bytes(), cancelled.get_token());
    assert(!cancelled_call && cancelled_call.error().code == rpc::ErrorCode::cancelled);

    assert(sum_calls==1&&product_calls==1);
    LocalDispatcher::Limits small;small.max_request_bytes=request->size()-1;
    LocalDispatcher bounded(table,small);
    auto rejected=retained.call(bounded,math_interface,shared_ordinal,request->bytes());
    assert(!rejected&&rejected.error().code==rpc::ErrorCode::limit&&sum_calls==1);
    registered = std::unexpected(rpc::Error{rpc::ErrorCode::failed, "release original reference"});
    auto still_alive = retained.call(dispatcher, math_interface, shared_ordinal, request->bytes());
    assert(still_alive&&sum_calls==2);
    retained = CapabilityRef{};
    auto released = table.resolve(retained_id);
    assert(!released && released.error().code == rpc::ErrorCode::invalid_capability);
    auto only_ref = register_service(table, std::make_shared<ServiceRouter>(0));
    assert(only_ref);
    const auto released_id = only_ref->id();
    only_ref = std::unexpected(rpc::Error{rpc::ErrorCode::failed, "release test reference"});
    auto expired = table.resolve(released_id);
    assert(!expired && expired.error().code == rpc::ErrorCode::invalid_capability);

    assert(released_id.slot==retained_id.slot&&released_id.generation!=retained_id.generation);
    std::cout<<"PASS typed ServiceRouter single local table entry\n"
             <<"Observed routes="<<router->size()<<" sum="<<sum->value<<" product="<<product->value
             <<" sum_calls="<<sum_calls<<" product_calls="<<product_calls
             <<" duplicate=1 route_budget=1 table_budget=1 request_budget=1 cancelled=1"
             <<" reused_slot="<<released_id.slot<<" prior_generation="<<retained_id.generation
             <<" replacement_generation="<<released_id.generation<<"\n";
    return 0;
}
