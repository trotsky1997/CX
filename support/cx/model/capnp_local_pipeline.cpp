// SPDX-License-Identifier: Apache-2.0
#include <cx/model/capnp_local_pipeline.hpp>

#include <exception>
#include <string>
#include <utility>

namespace cx::model::capnp::rpc {
namespace {

Error pipeline_error(ErrorCode code, const char* message) {
    return Error{code, message};
}

QuestionResult failure_result(std::string message) {
    return {QuestionState::rejected, std::move(message)};
}

QuestionResult cancelled_result() {
    return {QuestionState::cancelled, std::string("Local pipeline job cancelled")};
}

} // namespace

LocalPipeline::LocalPipeline(LocalRpcSession& session, std::size_t max_jobs)
    : session_(session), max_jobs_(max_jobs) {}

LocalPipeline::~LocalPipeline() { close(); }

std::expected<LocalPipelineId, Error> LocalPipeline::reserve_job() {
    if (closed_ || session_.closed())
        return std::unexpected(pipeline_error(ErrorCode::closed, "Local pipeline or session is closed"));
    if (jobs_.size() >= max_jobs_ || next_id_ == 0)
        return std::unexpected(pipeline_error(ErrorCode::limit, "Local pipeline job limit reached"));
    const auto id = next_id_++;
    jobs_.try_emplace(id);
    return id;
}

std::expected<LocalPipelineId, Error> LocalPipeline::submit(LocalPipelineCall call) {
    auto id = reserve_job();
    if (!id) return std::unexpected(id.error());
    auto question = session_.submit(call.capability, call.interface_id, call.method_id,
                                    std::move(call.parameters));
    if (!question) {
        jobs_.erase(*id);
        return std::unexpected(question.error());
    }
    auto& job = jobs_.at(*id);
    job.question = *question;
    job.state = State::active;
    return *id;
}

std::expected<LocalPipelineId, Error> LocalPipeline::then(
    LocalPipelineId parent, LocalPipelineContinuation continuation) {
    if (closed_ || session_.closed())
        return std::unexpected(pipeline_error(ErrorCode::closed, "Local pipeline or session is closed"));
    auto it = jobs_.find(parent);
    if (it == jobs_.end() || it->second.child)
        return std::unexpected(pipeline_error(ErrorCode::invalid_capability, "Unknown or claimed parent job"));
    if (!continuation)
        return std::unexpected(pipeline_error(ErrorCode::failed, "Local pipeline continuation is empty"));
    auto id = reserve_job();
    if (!id) return std::unexpected(id.error());
    auto& job = jobs_.at(*id);
    job.parent = parent;
    job.continuation = std::move(continuation);
    it->second.child = *id;
    return *id;
}

void LocalPipeline::finish(Job& job, QuestionResult result) {
    job.question.reset();
    job.result.emplace(std::move(result));
    job.state = State::done;
}

void LocalPipeline::release_parent(LocalPipelineId id, Job& job) noexcept {
    if (!job.parent) return;
    auto parent = jobs_.find(*job.parent);
    if (parent != jobs_.end() && parent->second.child == id)
        parent->second.child.reset();
    job.parent.reset();
}

void LocalPipeline::advance_waiting() {
    // IDs increase with dependency order, so a single pass also propagates
    // terminal failures through an entire chain.
    for (auto it = jobs_.begin(); it != jobs_.end(); ++it) {
        auto& job = it->second;
        if (job.state != State::waiting || !job.parent) continue;
        auto parent = jobs_.find(*job.parent);
        if (parent == jobs_.end() || parent->second.state != State::done) continue;
        auto result = std::move(*parent->second.result);
        jobs_.erase(parent);
        job.parent.reset();
        auto continuation = std::move(job.continuation);
        if (result.state != QuestionState::fulfilled) {
            finish(job, std::move(result));
            continue;
        }
        try {
            auto call = continuation(std::move(result));
            if (!call) {
                finish(job, call.error().code == ErrorCode::cancelled
                    ? cancelled_result() : failure_result(call.error().message));
                continue;
            }
            auto question = session_.submit(call->capability, call->interface_id,
                                            call->method_id, std::move(call->parameters));
            if (!question) {
                finish(job, question.error().code == ErrorCode::cancelled
                    ? cancelled_result() : failure_result(question.error().message));
                continue;
            }
            job.question = *question;
            job.state = State::active;
        } catch (const std::exception& e) {
            finish(job, failure_result(e.what()));
        } catch (...) {
            finish(job, failure_result("Local pipeline continuation threw a non-standard exception"));
        }
    }
}

std::size_t LocalPipeline::pump(std::size_t max_calls) {
    if (closed_ || max_calls == 0) return 0;
    std::size_t dispatched = 0;
    advance_waiting();
    while (dispatched < max_calls) {
        bool active = false;
        for (const auto& [id, job] : jobs_) {
            (void)id;
            if (job.state == State::active) { active = true; break; }
        }
        if (!active) break;
        const auto count = session_.pump(1);
        dispatched += count;
        for (auto& [id, job] : jobs_) {
            (void)id;
            if (job.state != State::active) continue;
            auto result = session_.consume(*job.question);
            if (result) {
                finish(job, std::move(*result));
            } else if (result.error().code != ErrorCode::failed) {
                finish(job, failure_result(result.error().message));
            }
        }
        advance_waiting();
        if (count == 0) break;
    }
    return dispatched;
}

std::expected<QuestionResult, Error> LocalPipeline::consume(LocalPipelineId id) {
    if (closed_)
        return std::unexpected(pipeline_error(ErrorCode::closed, "Local pipeline is closed"));
    auto it = jobs_.find(id);
    if (it == jobs_.end())
        return std::unexpected(pipeline_error(ErrorCode::invalid_capability, "Unknown local pipeline job"));
    if (it->second.child || it->second.state != State::done)
        return std::unexpected(pipeline_error(ErrorCode::failed, "Local pipeline result is pending or claimed"));
    auto result = std::move(*it->second.result);
    jobs_.erase(it);
    return result;
}

void LocalPipeline::cancel_active(Job& job) noexcept {
    if (!job.question) return;
    try {
        auto cancelled = session_.cancel(*job.question);
        if (!cancelled) (void)session_.consume(*job.question);
    } catch (...) {}
    job.question.reset();
}

std::expected<void, Error> LocalPipeline::cancel(LocalPipelineId id) {
    if (closed_)
        return std::unexpected(pipeline_error(ErrorCode::closed, "Local pipeline is closed"));
    auto it = jobs_.find(id);
    if (it == jobs_.end())
        return std::unexpected(pipeline_error(ErrorCode::invalid_capability, "Unknown local pipeline job"));
    auto& job = it->second;
    if (job.state == State::done)
        return std::unexpected(pipeline_error(ErrorCode::failed, "Local pipeline job is already complete"));
    release_parent(id, job);
    cancel_active(job);
    job.continuation = {};
    finish(job, cancelled_result());
    advance_waiting();
    return {};
}

void LocalPipeline::close() noexcept {
    if (closed_) return;
    closed_ = true;
    for (auto& [id, job] : jobs_) {
        (void)id;
        cancel_active(job);
    }
    jobs_.clear();
}

} // namespace cx::model::capnp::rpc
