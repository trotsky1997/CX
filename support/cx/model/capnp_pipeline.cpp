// SPDX-License-Identifier: Apache-2.0
#include <cx/model/capnp_pipeline.hpp>

#include <algorithm>
#include <limits>
#include <utility>

namespace cx::model::capnp::rpc {
namespace {
Error make_error(ErrorCode code, const char* message) { return Error{code, message}; }
}

LocalCapnpPipeline::LocalCapnpPipeline(LocalRpcSession& session, CapabilityTable& table, Limits limits)
    : session_(session), table_(table), limits_(limits) {}

LocalCapnpPipeline::~LocalCapnpPipeline() { close(); }

LocalCapnpPipeline::Promise* LocalCapnpPipeline::find(PipelinePromiseId id) noexcept {
    if (id.generation != generation_) return nullptr;
    auto it = promises_.find(id.id);
    return it == promises_.end() ? nullptr : &it->second;
}
const LocalCapnpPipeline::Promise* LocalCapnpPipeline::find(PipelinePromiseId id) const noexcept {
    if (id.generation != generation_) return nullptr;
    auto it = promises_.find(id.id);
    return it == promises_.end() ? nullptr : &it->second;
}

std::expected<PipelinePromiseId, Error> LocalCapnpPipeline::reserve() {
    if (closed_ || session_.closed()) return std::unexpected(make_error(ErrorCode::closed, "Pipeline is closed"));
    if (promises_.size() >= limits_.max_promises || next_promise_ == 0)
        return std::unexpected(make_error(ErrorCode::limit, "Pipeline promise limit reached"));
    const auto id = next_promise_++;
    promises_.emplace(id, Promise{});
    return PipelinePromiseId{id, generation_};
}

std::expected<PipelineCallId, Error> LocalCapnpPipeline::enqueue(
    PipelinePromiseId id, std::uint64_t interface_id, std::uint16_t method_id, ::cx::Buffer parameters) {
    if (closed_ || session_.closed()) return std::unexpected(make_error(ErrorCode::closed, "Pipeline is closed"));
    auto* promise = find(id);
    if (!promise) return std::unexpected(make_error(ErrorCode::failed, "Unknown pipeline promise"));
    if (promise->state == Promise::State::failed) return std::unexpected(*promise->error);
    if (promise->state == Promise::State::resolved) {
        auto submitted = session_.submit(promise->capability, interface_id, method_id, std::move(parameters));
        if (!submitted) return std::unexpected(submitted.error());
        if (next_call_ == 0) return std::unexpected(make_error(ErrorCode::limit, "Pipeline call ID exhausted"));
        PipelineCallId call{next_call_++, generation_};
        promise->dispatched.emplace(call.id, *submitted);
        return call;
    }
    if (queued_calls_ >= limits_.max_queued_calls || parameters.size() > limits_.max_queued_bytes - queued_bytes_)
        return std::unexpected(make_error(ErrorCode::limit, "Pipeline queue limit reached"));
    if (next_call_ == 0) return std::unexpected(make_error(ErrorCode::limit, "Pipeline call ID exhausted"));
    PipelineCallId call{next_call_++, generation_};
    queued_bytes_ += parameters.size();
    ++queued_calls_;
    promise->queued.push_back(QueuedCall{call, interface_id, method_id, std::move(parameters)});
    return call;
}

std::expected<std::vector<LocalQuestionId>, Error> LocalCapnpPipeline::resolve(
    PipelinePromiseId id, CapabilityId capability) {
    if (closed_ || session_.closed()) return std::unexpected(make_error(ErrorCode::closed, "Pipeline is closed"));
    auto* promise = find(id);
    if (!promise) return std::unexpected(make_error(ErrorCode::failed, "Unknown pipeline promise"));
    if (promise->state != Promise::State::unresolved)
        return std::unexpected(make_error(ErrorCode::failed, "Pipeline promise is already terminal"));
    auto retained = table_.retain(capability);
    if (!retained) return std::unexpected(retained.error());
    promise->capability = capability;
    promise->state = Promise::State::resolved;
    std::vector<LocalQuestionId> questions;
    questions.reserve(promise->queued.size());
    while (!promise->queued.empty()) {
        auto call = std::move(promise->queued.front());
        promise->queued.pop_front();
        queued_bytes_ -= call.parameters.size();
        --queued_calls_;
        auto submitted = session_.submit(capability, call.interface_id, call.method_id, std::move(call.parameters));
        if (!submitted) {
            promise->error = submitted.error();
            promise->state = Promise::State::failed;
            // No result IDs can be returned after partial submission fails.
            // Roll back previously submitted calls while they're still queued.
            for (const auto& [_, question] : promise->dispatched) (void)session_.cancel(question);
            promise->dispatched.clear();
            (void)table_.release(capability);
            for (const auto& pending : promise->queued) { queued_bytes_ -= pending.parameters.size(); --queued_calls_; }
            promise->queued.clear();
            return std::unexpected(*promise->error);
        }
        promise->dispatched.emplace(call.id.id, *submitted);
        questions.push_back(*submitted);
    }
    return questions;
}

std::expected<void, Error> LocalCapnpPipeline::fail(PipelinePromiseId id, Error reason) {
    auto* promise = find(id);
    if (!promise) return std::unexpected(make_error(ErrorCode::failed, "Unknown pipeline promise"));
    if (promise->state != Promise::State::unresolved)
        return std::unexpected(make_error(ErrorCode::failed, "Pipeline promise is already terminal"));
    for (const auto& call : promise->queued) { queued_bytes_ -= call.parameters.size(); --queued_calls_; }
    promise->queued.clear();
    promise->error = std::move(reason);
    promise->state = Promise::State::failed;
    return {};
}

std::expected<void, Error> LocalCapnpPipeline::cancel(PipelineCallId call) {
    if (closed_ || call.generation != generation_) return std::unexpected(make_error(ErrorCode::closed, "Pipeline is closed"));
    for (auto& [id, promise] : promises_) {
        auto queued = std::find_if(promise.queued.begin(), promise.queued.end(), [&](const QueuedCall& c) { return c.id == call; });
        if (queued != promise.queued.end()) {
            queued_bytes_ -= queued->parameters.size(); --queued_calls_; promise.queued.erase(queued); return {};
        }
        auto dispatched = promise.dispatched.find(call.id);
        if (dispatched != promise.dispatched.end()) {
            auto result = session_.cancel(dispatched->second);
            if (result) promise.dispatched.erase(dispatched);
            return result;
        }
    }
    return std::unexpected(make_error(ErrorCode::failed, "Unknown pipeline call"));
}

std::expected<QuestionResult, Error> LocalCapnpPipeline::consume(PipelineCallId call) {
    if (closed_ || call.generation != generation_)
        return std::unexpected(make_error(ErrorCode::closed, "Pipeline is closed"));
    for (auto& [id, promise] : promises_) {
        const auto queued = std::find_if(promise.queued.begin(), promise.queued.end(),
            [&](const QueuedCall& item) { return item.id == call; });
        if (queued != promise.queued.end())
            return std::unexpected(make_error(ErrorCode::limit, "Pipeline call is pending resolution"));
        auto dispatched = promise.dispatched.find(call.id);
        if (dispatched != promise.dispatched.end()) {
            auto result = session_.consume(dispatched->second);
            if (result || result.error().code != ErrorCode::limit) promise.dispatched.erase(dispatched);
            return result;
        }
    }
    return std::unexpected(make_error(ErrorCode::failed, "Unknown pipeline call"));
}

std::optional<Error> LocalCapnpPipeline::failure(PipelinePromiseId id) const {
    auto* promise = find(id);
    return promise ? promise->error : std::optional<Error>{};
}

void LocalCapnpPipeline::close() noexcept {
    if (closed_) return;
    closed_ = true;
    for (auto& [id, promise] : promises_) {
        for (const auto& [_, question] : promise.dispatched) {
            try {
                if (!session_.cancel(question)) (void)session_.consume(question);
            } catch (...) {}
        }
        if (promise.state == Promise::State::resolved) (void)table_.release(promise.capability);
    }
    promises_.clear();
    queued_calls_ = queued_bytes_ = 0;
}

} // namespace cx::model::capnp::rpc
