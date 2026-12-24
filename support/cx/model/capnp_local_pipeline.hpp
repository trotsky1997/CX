// SPDX-License-Identifier: Apache-2.0
#pragma once

#include <cx/model/capnp_local_rpc.hpp>

#include <cstddef>
#include <cstdint>
#include <expected>
#include <functional>
#include <map>
#include <optional>

namespace cx::model::capnp::rpc {

using LocalPipelineId = std::uint64_t;

struct LocalPipelineCall {
    CapabilityId capability;
    std::uint64_t interface_id;
    std::uint16_t method_id;
    ::cx::Buffer parameters;
};

// Receives the sole ownership of a fulfilled parent result. The returned call
// owns its parameters until they are submitted to the session.
using LocalPipelineContinuation =
    std::function<std::expected<LocalPipelineCall, Error>(QuestionResult)>;

// Single-threaded, caller-pumped, in-process coordination only. The session
// must outlive the coordinator and be reserved for its use while it is open.
// Callbacks must not reenter the coordinator or close the session. The session
// remains owned by the caller and is never closed by the coordinator.
class LocalPipeline {
public:
    explicit LocalPipeline(LocalRpcSession& session, std::size_t max_jobs = 128);
    ~LocalPipeline();

    LocalPipeline(const LocalPipeline&) = delete;
    LocalPipeline& operator=(const LocalPipeline&) = delete;

    [[nodiscard]] std::expected<LocalPipelineId, Error> submit(LocalPipelineCall call);

    // A parent can have one child. Once attached, its result belongs to the
    // child and cannot be consumed separately. A child cancelled before its
    // callback runs releases the parent for consumption or another child.
    [[nodiscard]] std::expected<LocalPipelineId, Error> then(
        LocalPipelineId parent, LocalPipelineContinuation continuation);

    // Dispatch at most max_calls session calls. Ready continuations are also
    // advanced, including failure propagation. A zero budget does no work.
    [[nodiscard]] std::size_t pump(std::size_t max_calls = 1);

    // Terminal results occupy a job slot until consumed or transferred to a
    // child. A pending or claimed result cannot be consumed.
    [[nodiscard]] std::expected<QuestionResult, Error> consume(LocalPipelineId job);
    [[nodiscard]] std::expected<void, Error> cancel(LocalPipelineId job);
    void close() noexcept;
    [[nodiscard]] bool closed() const noexcept { return closed_; }
    [[nodiscard]] std::size_t size() const noexcept { return jobs_.size(); }

private:
    enum class State { waiting, active, done };
    struct Job {
        State state = State::waiting;
        std::optional<LocalQuestionId> question;
        std::optional<LocalPipelineId> parent;
        std::optional<LocalPipelineId> child;
        LocalPipelineContinuation continuation;
        std::optional<QuestionResult> result;
    };

    [[nodiscard]] std::expected<LocalPipelineId, Error> reserve_job();
    void finish(Job& job, QuestionResult result);
    void advance_waiting();
    void release_parent(LocalPipelineId id, Job& job) noexcept;
    void cancel_active(Job& job) noexcept;

    LocalRpcSession& session_;
    std::size_t max_jobs_;
    std::map<LocalPipelineId, Job> jobs_;
    LocalPipelineId next_id_ = 1;
    bool closed_ = false;
};

} // namespace cx::model::capnp::rpc
