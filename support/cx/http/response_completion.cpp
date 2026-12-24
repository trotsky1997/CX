// SPDX-License-Identifier: Apache-2.0
#include <cx/http/response_completion.hpp>
#include <mutex>
#include <vector>

namespace cx::http {

struct ResponseCompletion::State {
    mutable std::mutex mutex;
    CompletionStatus status = CompletionStatus::pending;
    // Destruction order matters even if delivery is never attempted.
    std::vector<std::shared_ptr<const void>> retained;
    Callback callback;
};

ResponseCompletion::ResponseCompletion(std::shared_ptr<State> state) noexcept : state_(std::move(state)) {}

ResponseCompletion ResponseCompletion::own(Callback callback) {
    if (!callback) return {};
    auto state = std::make_shared<State>();
    state->callback = std::move(callback);
    return ResponseCompletion(std::move(state));
}

CompletionStatus ResponseCompletion::status() const noexcept {
    if (!state_) return CompletionStatus::absent;
    std::lock_guard lock(state_->mutex);
    return state_->status;
}

bool ResponseCompletion::retain(std::shared_ptr<const void> value) const {
    if (!state_ || !value) return false;
    std::lock_guard lock(state_->mutex);
    if (state_->status != CompletionStatus::pending) return false;
    state_->retained.push_back(std::move(value));
    return true;
}

bool ResponseCompletion::complete() const noexcept {
    // Keep the state alive if the callback releases the object that called us.
    auto state = state_;
    if (!state) return false;
    std::vector<std::shared_ptr<const void>> retained;
    Callback callback;
    {
        std::lock_guard lock(state->mutex);
        if (state->status != CompletionStatus::pending) return false;
        state->status = CompletionStatus::running;
        retained = std::move(state->retained);
        callback = std::move(state->callback);
    }
    try { callback(); } catch (...) {}
    // Clear callback captures before request/context owners, outside the lock.
    callback = {};
    retained.clear();
    {
        std::lock_guard lock(state->mutex);
        state->status = CompletionStatus::completed;
    }
    return true;
}

bool ResponseCompletion::cancel() const noexcept {
    auto state = state_;
    if (!state) return false;
    std::vector<std::shared_ptr<const void>> retained;
    Callback callback;
    {
        std::lock_guard lock(state->mutex);
        if (state->status != CompletionStatus::pending) return false;
        state->status = CompletionStatus::cancelled;
        retained = std::move(state->retained);
        callback = std::move(state->callback);
    }
    callback = {};
    retained.clear();
    return true;
}

} // namespace cx::http
