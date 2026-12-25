// SPDX-License-Identifier: Apache-2.0
#include <cx/api/background_tasks.hpp>
#include <mutex>
#include <vector>

namespace cx::api {

struct BackgroundTasks::State {
    explicit State(BackgroundTaskOptions options) : max_tasks(options.max_tasks) {}
    mutable std::mutex mutex;
    const std::size_t max_tasks;
    bool attached = false;
    bool consumed = false;
    cx::http::CompletionStatus status = cx::http::CompletionStatus::pending;
    std::size_t registered = 0, started = 0, succeeded = 0, failed = 0;
    std::vector<std::function<void()>> tasks;
};

struct BackgroundTasks::Action {
    explicit Action(std::shared_ptr<State> value) : state(std::move(value)) {}
    std::shared_ptr<State> state;
    ~Action() {
        // Cancellation/destruction releases all task captures even if callers
        // retain a BackgroundTasks value merely to inspect its report.
        std::vector<std::function<void()>> discarded;
        {
            std::lock_guard lock(state->mutex);
            if (!state->consumed) state->status = cx::http::CompletionStatus::cancelled;
            state->consumed = true;
            discarded = std::move(state->tasks);
        }
    }
    void run() {
        std::vector<std::function<void()>> tasks;
        {
            std::lock_guard lock(state->mutex);
            if (state->consumed) return;
            state->consumed = true;
            state->status = cx::http::CompletionStatus::running;
            tasks = std::move(state->tasks);
        }
        for (auto& task : tasks) {
            { std::lock_guard lock(state->mutex); ++state->started; }
            bool succeeded = false;
            try { task(); succeeded = true; } catch (...) {}
            { std::lock_guard lock(state->mutex); succeeded ? ++state->succeeded : ++state->failed; }
            // Release each completed task before starting the next one.
            task = {};
        }
        { std::lock_guard lock(state->mutex); state->status = cx::http::CompletionStatus::completed; }
    }
};

BackgroundTasks::BackgroundTasks(BackgroundTaskOptions options) : state_(std::make_shared<State>(options)) {
    auto action = std::make_shared<Action>(state_);
    completion_ = cx::http::ResponseCompletion::own([action = std::move(action)] { action->run(); });
}

std::expected<void, BackgroundTaskError> BackgroundTasks::add(std::function<void()> task) {
    if (!task) return std::unexpected(BackgroundTaskError::empty_task);
    if (!state_) return std::unexpected(BackgroundTaskError::sealed);
    std::lock_guard lock(state_->mutex);
    if (state_->attached || state_->consumed) return std::unexpected(BackgroundTaskError::sealed);
    if (state_->tasks.size() >= state_->max_tasks) return std::unexpected(BackgroundTaskError::task_limit);
    state_->tasks.push_back(std::move(task));
    ++state_->registered;
    return {};
}

std::expected<void, BackgroundTaskError> BackgroundTasks::attach(cx::http::Response& response) {
    if (!state_) return std::unexpected(BackgroundTaskError::sealed);
    std::lock_guard lock(state_->mutex);
    if (state_->attached) return std::unexpected(BackgroundTaskError::already_attached);
    if (state_->consumed) return std::unexpected(BackgroundTaskError::sealed);
    if (response.completion) return std::unexpected(BackgroundTaskError::response_has_completion);
    response.completion = std::move(completion_);
    state_->attached = true;
    return {};
}

std::expected<void, BackgroundTaskError> BackgroundTasks::cancel_unattached() {
    if (!state_) return std::unexpected(BackgroundTaskError::sealed);
    cx::http::ResponseCompletion completion;
    {
        std::lock_guard lock(state_->mutex);
        if (state_->attached) return std::unexpected(BackgroundTaskError::already_attached);
        if (state_->consumed) return std::unexpected(BackgroundTaskError::sealed);
        state_->consumed = true;
        state_->status = cx::http::CompletionStatus::cancelled;
        completion = std::move(completion_);
    }
    // Cancellation discards the Action and captures; their destructors may
    // acquire the task-state mutex, so do it only after leaving the lock.
    (void)completion.cancel();
    return {};
}

BackgroundTaskReport BackgroundTasks::report() const {
    BackgroundTaskReport result;
    if (state_) {
        std::lock_guard lock(state_->mutex);
        result.registered = state_->registered;
        result.started = state_->started;
        result.succeeded = state_->succeeded;
        result.failed = state_->failed;
        result.status = state_->status;
    }
    return result;
}

} // namespace cx::api
