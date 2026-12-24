// SPDX-License-Identifier: Apache-2.0
#include <cx/model/capnp_local_rpc.hpp>
#include <algorithm>

namespace cx::model::capnp::rpc {

std::expected<LocalQuestionId, Error> LocalRpcSession::submit(
    CapabilityId capability, std::uint64_t interface_id,
    std::uint16_t method_id, ::cx::Buffer parameters) {
    if (closed_) return std::unexpected(error(ErrorCode::closed, "Local RPC session is closed"));
    if (generations_.size() >= limits_.max_pending ||
        parameters.size() > limits_.dispatch.max_request_bytes)
        return std::unexpected(error(ErrorCode::limit, "Local RPC request budget exceeded"));
    auto retained = table_.retain(capability);
    if (!retained) return std::unexpected(retained.error());
    auto id = questions_.create();
    if (!id) {
        (void)table_.release(capability);
        return std::unexpected(error(ErrorCode::limit, "Local RPC question limit reached"));
    }
    auto generation = next_generation_++;
    if (!generation) generation = next_generation_++;
    try {
        calls_.emplace(*id, PendingCall{capability, interface_id, method_id,
                                        std::move(parameters), generation});
        generations_.emplace(*id, generation);
        fifo_.push_back(*id);
    } catch (...) {
        calls_.erase(*id);
        generations_.erase(*id);
        (void)questions_.cancel(*id);
        (void)questions_.take(*id);
        (void)table_.release(capability);
        return std::unexpected(error(ErrorCode::limit, "Local RPC call allocation failed"));
    }
    return LocalQuestionId{*id, generation};
}

std::size_t LocalRpcSession::pump(std::size_t max_calls) {
    std::size_t completed = 0;
    while (!closed_ && completed < max_calls && !fifo_.empty()) {
        const auto id = fifo_.front();
        fifo_.pop_front();
        auto found = calls_.find(id);
        if (found == calls_.end()) continue;
        auto call = std::move(found->second);
        calls_.erase(found);
        auto reply = dispatcher_.dispatch(call.capability, call.interface_id,
                                          call.method_id, call.parameters.bytes());
        (void)table_.release(call.capability);
        if (closed_) break;
        if (reply) {
            if (!questions_.fulfill(id, std::move(*reply)))
                (void)questions_.reject(id, "Local RPC response budget exceeded");
        } else {
            (void)questions_.reject(id, reply.error().message.substr(0, 4096));
        }
        ++completed;
    }
    return completed;
}

std::expected<QuestionResult, Error> LocalRpcSession::consume(LocalQuestionId question) {
    if (closed_) return std::unexpected(error(ErrorCode::closed, "Local RPC session is closed"));
    const auto generation = generations_.find(question.id);
    if (generation == generations_.end() || generation->second != question.generation)
        return std::unexpected(error(ErrorCode::invalid_capability, "Unknown local question"));
    auto result = questions_.take(question.id);
    if (!result) return std::unexpected(error(ErrorCode::failed, "Question is pending"));
    generations_.erase(generation);
    return std::move(*result);
}

std::expected<void, Error> LocalRpcSession::cancel(LocalQuestionId question) {
    if (closed_) return std::unexpected(error(ErrorCode::closed, "Local RPC session is closed"));
    auto call = calls_.find(question.id);
    if (call == calls_.end() || call->second.generation != question.generation)
        return std::unexpected(error(ErrorCode::invalid_capability, "Unknown pending local question"));
    (void)table_.release(call->second.capability);
    calls_.erase(call);
    generations_.erase(question.id);
    const auto queued = std::find(fifo_.begin(), fifo_.end(), question.id);
    if (queued != fifo_.end()) fifo_.erase(queued);
    (void)questions_.cancel(question.id);
    (void)questions_.take(question.id);
    return {};
}

void LocalRpcSession::close() noexcept {
    if (closed_) return;
    closed_ = true;
    for (const auto& [id, call] : calls_) {
        (void)id;
        try { (void)table_.release(call.capability); } catch (...) {}
    }
    calls_.clear();
    generations_.clear();
    fifo_.clear();
    questions_.close();
}

} // namespace cx::model::capnp::rpc
