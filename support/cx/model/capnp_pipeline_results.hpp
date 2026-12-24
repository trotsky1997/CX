// SPDX-License-Identifier: Apache-2.0
#pragma once
#include "capnp_local_pipeline.hpp"
#include "capnp_model.hpp"
namespace cx::model::capnp::rpc {
std::expected<cx::Buffer, Error> take_pipeline_result(QuestionResult result);

template<binding_impl::BoundModel T>
std::expected<T, Error> decode_pipeline_result(
    QuestionResult result, binding_impl::CodecOptions options = {}) {
    auto bytes=take_pipeline_result(std::move(result));
    if (!bytes) return std::unexpected(bytes.error());
    auto decoded=binding_impl::decode_model<T>(bytes->bytes(),options);
    if (!decoded) return std::unexpected(Error{ErrorCode::failed,decoded.error().json()});
    return std::move(*decoded);
}

template<binding_impl::BoundModel T>
std::expected<T, Error> consume_pipeline_result(
    LocalPipeline& pipeline, LocalPipelineId job, binding_impl::CodecOptions options = {}) {
    auto result=pipeline.consume(job);
    if (!result) return std::unexpected(result.error());
    return decode_pipeline_result<T>(std::move(*result),options);
}

// The parent buffer is consumed once by the existing local pipeline. Only a
// successfully decoded parent can construct the next owning call.
template<binding_impl::BoundModel T, class Continuation>
std::expected<LocalPipelineId, Error> then_model_result(
    LocalPipeline& pipeline, LocalPipelineId parent, Continuation continuation,
    binding_impl::CodecOptions options = {}) {
    return pipeline.then(parent,[continuation=std::move(continuation),options](QuestionResult result) mutable
        -> std::expected<LocalPipelineCall, Error> {
        auto decoded=decode_pipeline_result<T>(std::move(result),options);
        if (!decoded) return std::unexpected(decoded.error());
        return continuation(std::move(*decoded));
    });
}
}
