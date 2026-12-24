// SPDX-License-Identifier: Apache-2.0
#include <cx/model/capnp_local_cancel.hpp>

#include <algorithm>
#include <utility>

namespace cx::model::capnp::rpc {

LocalCancelSession::LocalCancelSession(CapabilityTable& table)
    : LocalCancelSession(table, LocalRpcSession::Limits{}) {}

LocalCancelSession::LocalCancelSession(CapabilityTable& table, LocalRpcSession::Limits limits)
    : session_(table, limits), questions_(limits.max_pending, limits.max_response_bytes) {}

LocalCancelSession::~LocalCancelSession() { close(); }

std::optional<QuestionId> LocalCancelSession::submit(
    LocalRpcRequest request, Clock::time_point deadline, std::stop_token stop) {
    if(closed_)return std::nullopt;
    auto id = questions_.create();
    if (!id) return std::nullopt;
    try {
        queue_.push_back(Work{*id, std::move(request), deadline, stop});
    } catch (...) {
        (void)questions_.cancel(*id);
        (void)questions_.take(*id);
        throw;
    }
    return id;
}

std::size_t LocalCancelSession::pump(std::size_t max_calls) {
    std::size_t processed = 0;
    while (!closed_ && processed < max_calls && !queue_.empty()) {
        Work work = std::move(queue_.front());
        queue_.pop_front();
        ++processed;
        const auto stopped = [&] {
            return work.stop.stop_requested() || Clock::now() >= work.deadline;
        };
        if (stopped()) {
            (void)questions_.cancel(work.id);
            continue;
        }

        // Only one request is submitted to the owned session at a time.
        auto submitted = session_.submit(work.request.capability, work.request.interface_id,
            work.request.method_id, std::move(work.request.parameters));
        if (!submitted) {
            if (stopped()) (void)questions_.cancel(work.id);
            else (void)questions_.reject(work.id, "Local RPC submission failed");
            continue;
        }
        if (stopped()) {
            (void)session_.cancel(*submitted);
            (void)questions_.cancel(work.id);
            continue;
        }
        (void)session_.pump(1);
        auto result = session_.consume(*submitted);
        // Dispatch is synchronous. A stop or deadline during dispatch wins
        // over the result, which is destroyed here without being published.
        if (stopped()) {
            if (!result) (void)session_.cancel(*submitted);
            (void)questions_.cancel(work.id);
        } else if (!result) {
            (void)session_.cancel(*submitted);
            (void)questions_.reject(work.id, "Local RPC result unavailable");
        } else if (result->state == QuestionState::fulfilled) {
            if (!questions_.fulfill(work.id, std::move(*result).take_buffer()))
                (void)questions_.reject(work.id, "Local RPC response budget exceeded");
        } else if (result->state == QuestionState::rejected) {
            (void)questions_.reject(work.id, std::move(*result).take_error());
        } else {
            (void)questions_.cancel(work.id);
        }
    }
    return processed;
}

bool LocalCancelSession::cancel(QuestionId id) {
    if (!questions_.cancel(id)) return false;
    std::erase_if(queue_, [id](const Work& work) { return work.id == id; });
    return true;
}

std::optional<QuestionResult> LocalCancelSession::take(QuestionId id) {
    return questions_.take(id);
}

bool LocalCancelSession::release(QuestionId id) {
    auto state = questions_.state(id);
    if (!state) return false;
    if (*state == QuestionState::pending) (void)cancel(id);
    (void)questions_.take(id);
    return true;
}

void LocalCancelSession::close() noexcept {
    if (closed_) return;
    closed_ = true;
    queue_.clear();
    questions_.close();
    session_.close();
}

} // namespace cx::model::capnp::rpc
