// SPDX-License-Identifier: Apache-2.0
#pragma once

#include <cx/model/capnp_local_rpc.hpp>
#include <cx/model/capnp_pipeline_results.hpp>
#include <cx/model/capnp_service_binding.hpp>

#include <cstdint>
#include <expected>
#include <utility>

namespace cx::model::capnp::rpc {

// Owns the question and a capability reference. The session and capability
// table must outlive the call. All operations are caller-pumped and serialized.
template<binding_impl::BoundModel Response>
class TypedLocalCall {
    LocalRpcSession* session_ = nullptr;
    LocalQuestionId question_{};
    CapabilityRef capability_;
    binding_impl::CodecOptions options_{};

    template<binding_impl::BoundModel, binding_impl::BoundModel>
    friend class TypedLocalClient;

    TypedLocalCall(LocalRpcSession& session, LocalQuestionId question,
                   CapabilityRef capability, binding_impl::CodecOptions options)
        : session_(&session), question_(question), capability_(std::move(capability)),
          options_(options) {}

    void abandon() noexcept {
        if (session_) {
            try{
                // A fulfilled question is no longer cancellable but its owned
                // response must still be released when the call is discarded.
                if(!session_->cancel(question_))(void)session_->consume(question_);
            }catch(...){}
            session_ = nullptr;
        }
        capability_=CapabilityRef{};
    }

public:
    TypedLocalCall(const TypedLocalCall&) = delete;
    TypedLocalCall& operator=(const TypedLocalCall&) = delete;

    TypedLocalCall(TypedLocalCall&& other) noexcept
        : session_(std::exchange(other.session_, nullptr)), question_(other.question_),
          capability_(std::move(other.capability_)), options_(other.options_) {}

    TypedLocalCall& operator=(TypedLocalCall&& other) noexcept {
        if (this != &other) {
            abandon();
            session_ = std::exchange(other.session_, nullptr);
            question_ = other.question_;
            capability_ = std::move(other.capability_);
            options_ = other.options_;
        }
        return *this;
    }

    ~TypedLocalCall() { abandon(); }

    [[nodiscard]] std::expected<Response, Error> consume() {
        if (!session_)
            return std::unexpected(Error{ErrorCode::failed, "Typed call is inactive"});
        auto result = session_->consume(question_);
        if (!result) {
            if(result.error().code!=ErrorCode::failed)abandon();
            return std::unexpected(result.error());
        }
        session_ = nullptr;
        capability_=CapabilityRef{};
        return decode_pipeline_result<Response>(std::move(*result), options_);
    }

    [[nodiscard]] std::expected<void, Error> cancel() {
        if (!session_)
            return std::unexpected(Error{ErrorCode::failed, "Typed call is inactive"});
        auto result = session_->cancel(question_);
        if (result){session_ = nullptr;capability_=CapabilityRef{};}
        return result;
    }
};

// Owns a retained capability reference. The session and table must outlive it.
// IDs are supplied explicitly for each call.
template<binding_impl::BoundModel Request, binding_impl::BoundModel Response>
class TypedLocalClient {
    LocalRpcSession* session_;
    CapabilityRef capability_;
    binding_impl::CodecOptions request_options_;
    binding_impl::CodecOptions response_options_;

public:
    TypedLocalClient(LocalRpcSession& session, CapabilityRef capability,
                     binding_impl::CodecOptions request_options = {},
                     binding_impl::CodecOptions response_options = {})
        : session_(&session), capability_(std::move(capability)),
          request_options_(request_options), response_options_(response_options) {}

    [[nodiscard]] std::expected<TypedLocalCall<Response>, Error> submit(
        std::uint64_t interface_id, std::uint16_t method_id, const Request& request) {
        return submit_impl(interface_id, method_id, request);
    }

private:
    [[nodiscard]] std::expected<TypedLocalCall<Response>, Error> submit_impl(
        std::uint64_t interface_id, std::uint16_t method_id, const Request& request);
};

// Pipeline consumption and continuation use the same binding and error conversion.
template<binding_impl::BoundModel Response>
std::expected<Response, Error> consume_typed_local(
    LocalPipeline& pipeline, LocalPipelineId job, binding_impl::CodecOptions options = {}) {
    return consume_pipeline_result<Response>(pipeline, job, options);
}

template<binding_impl::BoundModel Parent, class Continuation>
std::expected<LocalPipelineId, Error> then_typed_local(
    LocalPipeline& pipeline, LocalPipelineId parent, Continuation continuation,
    binding_impl::CodecOptions options = {}) {
    return then_model_result<Parent>(pipeline, parent, std::move(continuation), options);
}

template<binding_impl::BoundModel Request, binding_impl::BoundModel Response>
std::expected<TypedLocalCall<Response>, Error> TypedLocalClient<Request, Response>::submit_impl(
    std::uint64_t interface_id, std::uint16_t method_id, const Request& request) {
    if (!capability_)
        return std::unexpected(Error{ErrorCode::invalid_capability, "Capability reference is empty"});
    auto bytes = binding_impl::encode_model(request, request_options_);
    if (!bytes) return std::unexpected(Error{ErrorCode::failed, bytes.error().json()});
    CapabilityRef retained = capability_;
    if (!retained)
        return std::unexpected(Error{ErrorCode::invalid_capability, "Capability could not be retained"});
    auto question = session_->submit(retained.id(), interface_id, method_id, std::move(*bytes));
    if (!question) return std::unexpected(question.error());
    return TypedLocalCall<Response>(*session_, *question, std::move(retained), response_options_);
}

} // namespace cx::model::capnp::rpc
