// SPDX-License-Identifier: Apache-2.0
#pragma once

#include <cx/model/capnp_dispatch.hpp>
#include <cx/model/capnp_questions.hpp>

#include <cstddef>
#include <cstdint>
#include <deque>
#include <expected>
#include <stop_token>
#include <unordered_map>

namespace cx::model::capnp::rpc {

struct LocalQuestionId {
    QuestionId id = 0;
    std::uint32_t generation = 0;
    constexpr bool operator==(const LocalQuestionId&) const = default;
};

// In-process, caller-pumped RPC lifecycle. This is not a wire protocol.
class LocalRpcSession {
public:
    struct Limits {
        std::size_t max_pending = 128;
        std::size_t max_response_bytes = 64 * 1024 * 1024;
        LocalDispatcher::Limits dispatch{};
    };

private:
    struct PendingCall {
        CapabilityId capability;
        std::uint64_t interface_id;
        std::uint16_t method_id;
        ::cx::Buffer parameters;
        std::uint32_t generation;
    };

    CapabilityTable& table_;
    LocalDispatcher dispatcher_;
    Limits limits_;
    Questions questions_;
    std::unordered_map<QuestionId, PendingCall> calls_;
    std::deque<QuestionId> fifo_;
    std::unordered_map<QuestionId, std::uint32_t> generations_;
    std::uint32_t next_generation_ = 1;
    bool closed_ = false;

    static Error error(ErrorCode code, const char* message) {
        return Error{code, message};
    }

public:
    explicit LocalRpcSession(CapabilityTable& table) : LocalRpcSession(table, Limits{}) {}
    LocalRpcSession(CapabilityTable& table, Limits limits)
        : table_(table), dispatcher_(table, limits.dispatch), limits_(limits),
          questions_(limits.max_pending, limits.max_response_bytes) {}
    ~LocalRpcSession() { close(); }

    LocalRpcSession(const LocalRpcSession&) = delete;
    LocalRpcSession& operator=(const LocalRpcSession&) = delete;

    [[nodiscard]] std::expected<LocalQuestionId, Error> submit(
        CapabilityId capability, std::uint64_t interface_id,
        std::uint16_t method_id, ::cx::Buffer parameters);
    [[nodiscard]] std::size_t pump(std::size_t max_calls = static_cast<std::size_t>(-1));
    // A known outstanding question that is not ready returns limit (would wait);
    // consuming it does not discard the question. Invalid identities remain errors.
    [[nodiscard]] std::expected<QuestionResult, Error> consume(LocalQuestionId question);
    [[nodiscard]] std::expected<void, Error> cancel(LocalQuestionId question);
    void close() noexcept;
    [[nodiscard]] bool closed() const noexcept { return closed_; }
    [[nodiscard]] std::size_t pending() const noexcept { return calls_.size(); }
};

} // namespace cx::model::capnp::rpc
