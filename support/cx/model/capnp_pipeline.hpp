// SPDX-License-Identifier: Apache-2.0
#pragma once

#include <cx/model/capnp_local_rpc.hpp>

#include <cstddef>
#include <cstdint>
#include <deque>
#include <expected>
#include <optional>
#include <string>
#include <unordered_map>
#include <vector>

namespace cx::model::capnp::rpc {

struct PipelinePromiseId {
    std::uint64_t id = 0;
    std::uint32_t generation = 0;
    constexpr bool operator==(const PipelinePromiseId&) const = default;
};

struct PipelineCallId {
    std::uint64_t id = 0;
    std::uint32_t generation = 0;
    constexpr bool operator==(const PipelineCallId&) const = default;
};

// Local-only deferred dispatch. The session and table must outlive this helper.
class LocalCapnpPipeline {
public:
    struct Limits {
        std::size_t max_promises = 128;
        std::size_t max_queued_calls = 256;
        std::size_t max_queued_bytes = 64 * 1024 * 1024;
    };

    explicit LocalCapnpPipeline(LocalRpcSession& session, CapabilityTable& table)
        : LocalCapnpPipeline(session, table, Limits{}) {}
    LocalCapnpPipeline(LocalRpcSession& session, CapabilityTable& table, Limits limits);
    ~LocalCapnpPipeline();
    LocalCapnpPipeline(const LocalCapnpPipeline&) = delete;
    LocalCapnpPipeline& operator=(const LocalCapnpPipeline&) = delete;

    [[nodiscard]] std::expected<PipelinePromiseId, Error> reserve();
    [[nodiscard]] std::expected<PipelineCallId, Error> enqueue(
        PipelinePromiseId promise, std::uint64_t interface_id,
        std::uint16_t method_id, ::cx::Buffer parameters);
    // Returns real session question IDs in queued FIFO order.
    [[nodiscard]] std::expected<std::vector<LocalQuestionId>, Error> resolve(
        PipelinePromiseId promise, CapabilityId capability);
    [[nodiscard]] std::expected<void, Error> fail(PipelinePromiseId promise, Error reason);
    [[nodiscard]] std::expected<void, Error> cancel(PipelineCallId call);
    // Consumes a dispatched question once, including calls enqueued after
    // resolution. A pending or not-yet-resolved call returns limit (would wait).
    [[nodiscard]] std::expected<QuestionResult, Error> consume(PipelineCallId call);
    [[nodiscard]] std::optional<Error> failure(PipelinePromiseId promise) const;
    void close() noexcept;
    [[nodiscard]] bool closed() const noexcept { return closed_; }

private:
    struct QueuedCall {
        PipelineCallId id;
        std::uint64_t interface_id;
        std::uint16_t method_id;
        ::cx::Buffer parameters;
    };
    struct Promise {
        enum class State { unresolved, resolved, failed } state = State::unresolved;
        CapabilityId capability{};
        std::deque<QueuedCall> queued;
        std::unordered_map<std::uint64_t, LocalQuestionId> dispatched;
        std::optional<Error> error;
    };
    LocalRpcSession& session_;
    CapabilityTable& table_;
    Limits limits_;
    std::unordered_map<std::uint64_t, Promise> promises_;
    std::size_t queued_calls_ = 0, queued_bytes_ = 0;
    std::uint64_t next_promise_ = 1, next_call_ = 1;
    std::uint32_t generation_ = 1;
    bool closed_ = false;

    [[nodiscard]] Promise* find(PipelinePromiseId id) noexcept;
    [[nodiscard]] const Promise* find(PipelinePromiseId id) const noexcept;
};

} // namespace cx::model::capnp::rpc
