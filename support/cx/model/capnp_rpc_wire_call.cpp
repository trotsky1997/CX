// SPDX-License-Identifier: Apache-2.0
#include "capnp_rpc_wire_call.hpp"
#include <cstdint>
#include <utility>

namespace cx::model::capnp::rpc::standard {
namespace {

constexpr wire::StructLayout kCallLayout{3, 3};
constexpr std::uint64_t kQuestionBit = 0;
constexpr std::uint64_t kMethodIdBit = 32;
constexpr std::uint64_t kSendResultsToDiscriminantBit = 48;
constexpr std::uint64_t kInterfaceIdBit = 64;
constexpr std::uint64_t kAllowThirdPartyTailCallBit = 128;
constexpr std::uint64_t kNoPromisePipeliningBit = 129;
constexpr std::uint64_t kOnlyPromisePipelineBit = 130;
constexpr std::size_t kTargetPointerIndex = 0;
constexpr std::size_t kParamsPointerIndex = 1;
constexpr std::uint16_t kSendResultsToCaller = 0;

}  // namespace

wire::Result<void> encode_call(wire::PointerBuilder builder, const Call& call, wire::Limits limits) {
    auto s = builder.init_struct(kCallLayout);
    if (!s) return std::unexpected(s.error());

    if (auto r = s->set_scalar<std::uint32_t>(kQuestionBit, call.question); !r) {
        return std::unexpected(r.error());
    }
    if (auto r = s->set_scalar<std::uint16_t>(kMethodIdBit, call.method_id); !r) {
        return std::unexpected(r.error());
    }
    if (auto r = s->set_scalar<std::uint16_t>(kSendResultsToDiscriminantBit, kSendResultsToCaller); !r) {
        return std::unexpected(r.error());
    }
    if (auto r = s->set_scalar<std::uint64_t>(kInterfaceIdBit, call.interface_id); !r) {
        return std::unexpected(r.error());
    }
    if (auto r = s->set_scalar<bool>(kAllowThirdPartyTailCallBit, false); !r) {
        return std::unexpected(r.error());
    }
    if (auto r = s->set_scalar<bool>(kNoPromisePipeliningBit, call.no_promise_pipelining); !r) {
        return std::unexpected(r.error());
    }
    if (auto r = s->set_scalar<bool>(kOnlyPromisePipelineBit, false); !r) {
        return std::unexpected(r.error());
    }

    auto target_ptr = s->pointer(kTargetPointerIndex);
    if (!target_ptr) return std::unexpected(target_ptr.error());
    if (auto r = encode_target(*target_ptr, call.target); !r) {
        return std::unexpected(r.error());
    }

    auto params_ptr = s->pointer(kParamsPointerIndex);
    if (!params_ptr) return std::unexpected(params_ptr.error());
    if (auto r = encode_payload(*params_ptr, call.parameters, limits); !r) {
        return std::unexpected(r.error());
    }

    return {};
}

wire::Result<Call> decode_call(wire::PointerReader reader, wire::Limits limits) {
    auto s = reader.as_struct();
    if (!s) return std::unexpected(s.error());

    auto send_results_to = s->scalar<std::uint16_t>(kSendResultsToDiscriminantBit);
    if (!send_results_to) return std::unexpected(send_results_to.error());
    if (*send_results_to != kSendResultsToCaller) {
        return std::unexpected(wire::Error{
            wire::ErrorCode::invalid_value,
            s->position(),
            "Unsupported Call.sendResultsTo routing: only caller is supported"
        });
    }

    auto question = s->scalar<std::uint32_t>(kQuestionBit);
    if (!question) return std::unexpected(question.error());

    auto method_id = s->scalar<std::uint16_t>(kMethodIdBit);
    if (!method_id) return std::unexpected(method_id.error());

    auto interface_id = s->scalar<std::uint64_t>(kInterfaceIdBit);
    if (!interface_id) return std::unexpected(interface_id.error());

    auto no_promise_pipelining = s->scalar<bool>(kNoPromisePipeliningBit);
    if (!no_promise_pipelining) return std::unexpected(no_promise_pipelining.error());

    auto target = decode_target(s->pointer(kTargetPointerIndex));
    if (!target) return std::unexpected(target.error());

    auto parameters = decode_payload(s->pointer(kParamsPointerIndex), limits);
    if (!parameters) return std::unexpected(parameters.error());

    Call call;
    call.question = *question;
    call.target = std::move(*target);
    call.interface_id = *interface_id;
    call.method_id = *method_id;
    call.no_promise_pipelining = *no_promise_pipelining;
    call.parameters = std::move(*parameters);
    return call;
}

}  // namespace cx::model::capnp::rpc::standard
