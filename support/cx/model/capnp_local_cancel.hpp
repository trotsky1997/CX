// SPDX-License-Identifier: Apache-2.0
#pragma once

#include <cx/model/capnp_rpc_deadline.hpp>

#include <chrono>
#include <cstddef>
#include <deque>
#include <optional>
#include <stop_token>

namespace cx::model::capnp::rpc {

// Owns a local session and its queued requests. All methods must be called
// on the owning thread. A stop source may be requested from another thread.
class LocalCancelSession {
public:
    using Clock = std::chrono::steady_clock;

    explicit LocalCancelSession(CapabilityTable& table);
    LocalCancelSession(CapabilityTable& table, LocalRpcSession::Limits limits);
    ~LocalCancelSession();

    LocalCancelSession(const LocalCancelSession&) = delete;
    LocalCancelSession& operator=(const LocalCancelSession&) = delete;

    [[nodiscard]] std::optional<QuestionId> submit(
        LocalRpcRequest request, Clock::time_point deadline, std::stop_token stop = {});
    [[nodiscard]] std::size_t pump(std::size_t max_calls = static_cast<std::size_t>(-1));
    [[nodiscard]] bool cancel(QuestionId id);
    [[nodiscard]] std::optional<QuestionResult> take(QuestionId id);

    // Discards any retained result. Pending work is cancelled first.
    // Returns false for an unknown or already released ID.
    [[nodiscard]] bool release(QuestionId id);
    void close() noexcept;
    [[nodiscard]] bool closed() const noexcept { return closed_; }
    [[nodiscard]] std::size_t pending() const { return questions_.pending(); }

private:
    struct Work {
        QuestionId id;
        LocalRpcRequest request;
        Clock::time_point deadline;
        std::stop_token stop;
    };

    LocalRpcSession session_;
    Questions questions_;
    std::deque<Work> queue_;
    bool closed_ = false;
};

} // namespace cx::model::capnp::rpc
