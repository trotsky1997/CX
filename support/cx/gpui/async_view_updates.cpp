#include "async_view_updates.hpp"

namespace cx::gpui {

std::string_view to_string(UpdateStatus status) noexcept {
    switch (status) {
        case UpdateStatus::Applied:
            return "Applied";
        case UpdateStatus::Cancelled:
            return "Cancelled";
        case UpdateStatus::ViewExpired:
            return "ViewExpired";
        case UpdateStatus::QueueRejected:
            return "QueueRejected";
        case UpdateStatus::DispatcherDropped:
            return "DispatcherDropped";
        case UpdateStatus::Failed:
            return "Failed";
    }
    return "Unknown";
}

namespace detail {

bool UpdateOperation::try_begin_execute() noexcept {
    std::lock_guard lock(mutex_);
    if (phase_ != Phase::Pending) {
        return false;
    }
    phase_ = Phase::Executing;
    return true;
}

void UpdateOperation::finish_applied() noexcept {
    std::unique_lock lock(mutex_);
    if (phase_ != Phase::Executing) {
        return;
    }
    complete_locked(lock, UpdateStatus::Applied);
}

void UpdateOperation::finish_failed(std::exception_ptr error) noexcept {
    std::unique_lock lock(mutex_);
    if (phase_ == Phase::Terminal) {
        return;
    }
    complete_locked(lock, UpdateStatus::Failed, std::move(error));
}

void UpdateOperation::cancel() noexcept {
    std::unique_lock lock(mutex_);
    if (phase_ != Phase::Pending) {
        return;
    }
    complete_locked(lock, UpdateStatus::Cancelled);
}

void UpdateOperation::mark_view_expired() noexcept {
    std::unique_lock lock(mutex_);
    if (phase_ != Phase::Pending) {
        return;
    }
    complete_locked(lock, UpdateStatus::ViewExpired);
}

void UpdateOperation::mark_rejected() noexcept {
    std::unique_lock lock(mutex_);
    if (phase_ != Phase::Pending) {
        return;
    }
    complete_locked(lock, UpdateStatus::QueueRejected);
}

void UpdateOperation::mark_dispatcher_dropped() noexcept {
    std::unique_lock lock(mutex_);
    if (phase_ != Phase::Pending) {
        return;
    }
    complete_locked(lock, UpdateStatus::DispatcherDropped);
}

bool UpdateOperation::begin_suspend(std::coroutine_handle<> continuation) noexcept {
    std::lock_guard lock(mutex_);
    if (phase_ == Phase::Terminal) {
        return false;
    }
    continuation_ = continuation;
    suspending_ = true;
    return true;
}

bool UpdateOperation::commit_suspend() noexcept {
    std::lock_guard lock(mutex_);
    suspending_ = false;
    if (phase_ == Phase::Terminal) {
        continuation_ = {};
        return false;
    }
    return true;
}

void UpdateOperation::detach_awaiter() noexcept {
    std::lock_guard lock(mutex_);
    continuation_ = {};
    suspending_ = false;
}

UpdateStatus UpdateOperation::status() const noexcept {
    std::lock_guard lock(mutex_);
    return status_;
}

bool UpdateOperation::is_done() const noexcept {
    std::lock_guard lock(mutex_);
    return phase_ == Phase::Terminal;
}

std::exception_ptr UpdateOperation::error() const noexcept {
    std::lock_guard lock(mutex_);
    return error_;
}

void UpdateOperation::complete_locked(std::unique_lock<std::mutex>& lock,
                                      UpdateStatus terminal_status,
                                      std::exception_ptr error) noexcept {
    phase_ = Phase::Terminal;
    status_ = terminal_status;
    error_ = std::move(error);
    if (suspending_) {
        return;
    }
    const auto continuation = std::exchange(continuation_, {});
    lock.unlock();
    if (continuation) {
        continuation.resume();
    }
}

} // namespace detail

UpdateTicket::UpdateTicket(std::shared_ptr<detail::UpdateOperation> operation) noexcept
    : operation_(std::move(operation)) {}

bool UpdateTicket::is_done() const noexcept {
    return !operation_ || operation_->is_done();
}

bool UpdateTicket::applied() const noexcept {
    return operation_ && operation_->status() == UpdateStatus::Applied;
}

UpdateStatus UpdateTicket::status() const noexcept {
    return operation_ ? operation_->status() : UpdateStatus::QueueRejected;
}

std::exception_ptr UpdateTicket::error() const noexcept {
    return operation_ ? operation_->error() : std::exception_ptr{};
}

bool UpdateTicket::cancel() noexcept {
    if (!operation_) {
        return false;
    }
    operation_->cancel();
    return operation_->status() == UpdateStatus::Cancelled;
}

UpdateScope::~UpdateScope() {
    if (source_.stop_possible()) {
        (void)source_.request_stop();
    }
}

std::stop_token UpdateScope::token() const noexcept {
    return source_.get_token();
}

bool UpdateScope::cancel() noexcept {
    return source_.stop_possible() && source_.request_stop();
}

bool UpdateScope::stop_requested() const noexcept {
    return source_.stop_requested();
}

} // namespace cx::gpui
