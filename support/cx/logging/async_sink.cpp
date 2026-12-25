// SPDX-License-Identifier: Apache-2.0
#include "async_sink.hpp"

#include <algorithm>
#include <exception>
#include <utility>

namespace cx::logging {
namespace {
Error async_error(ErrorCode code, const char* message) {
    return Error{code, message};
}
}

AsyncSink::AsyncSink(std::shared_ptr<Sink> downstream, AsyncOptions options)
    : downstream_(std::move(downstream)), capacity_(options.capacity), overflow_(options.overflow) {
    if (!downstream_ || capacity_ == 0) throw std::invalid_argument("AsyncSink requires a sink and nonzero capacity");
    worker_ = std::thread([this] { run(); });
    worker_id_ = worker_.get_id();
}

AsyncSink::~AsyncSink() {
    (void)close(AsyncCloseMode::drain);
}

Result<AsyncWrite> AsyncSink::submit(const Event& event) {
    Event copy;
    try { copy = event; }
    catch (...) { return std::unexpected(async_error(ErrorCode::allocation, "could not copy event")); }

    std::unique_lock lock(mutex_);
    if (closing_) return std::unexpected(async_error(ErrorCode::closed, "async sink is closed"));
    if (overflow_ == AsyncOverflow::block && std::this_thread::get_id() != worker_id_)
        space_.wait(lock, [this] { return closing_ || queue_.size() < capacity_; });
    if (closing_) return std::unexpected(async_error(ErrorCode::closed, "async sink is closed"));
    if (queue_.size() >= capacity_) {
        ++stats_.dropped;
        if (overflow_ == AsyncOverflow::drop_newest) {
            AsyncWrite result; result.dropped = true;
            return result;
        }
        return std::unexpected(async_error(ErrorCode::full, "async sink queue is full"));
    }
    const auto sequence = ++next_sequence_;
    try { queue_.push_back(Item{std::move(copy), sequence}); }
    catch (...) { --next_sequence_; return std::unexpected(async_error(ErrorCode::allocation, "could not enqueue event")); }
    ++stats_.accepted;
    lock.unlock();
    changed_.notify_one();
    AsyncWrite result; result.accepted = true; result.sequence = sequence;
    return result;
}

Result<void> AsyncSink::write(const Event& event) {
    auto result = submit(event);
    if (!result) return std::unexpected(result.error());
    if (result->dropped) return std::unexpected(async_error(ErrorCode::full, "event dropped by async sink"));
    return {};
}

Result<void> AsyncSink::flush() {
    std::unique_lock lock(mutex_);
    if (!worker_done_ && std::this_thread::get_id() == worker_id_)
        return std::unexpected(async_error(ErrorCode::cancelled, "flush from async worker would deadlock"));
    const auto barrier = next_sequence_;
    completed_.wait(lock, [this, barrier] {
        return completed_sequence_ >= barrier || worker_done_ ||
               (cancelled_from_ != 0 && barrier >= cancelled_from_);
    });
    if ((cancelled_from_ != 0 && barrier >= cancelled_from_) || completed_sequence_ < barrier) return std::unexpected(async_error(ErrorCode::cancelled, "flush barrier was cancelled"));
    lock.unlock();
    // Flush the downstream even if an earlier write failed. If this flush
    // itself fails, keep all pending delivery failures for later observation.
    try {
        std::lock_guard downstream_lock(downstream_mutex_);
        auto result = downstream_->flush();
        if (!result) return result;
    } catch (...) { return std::unexpected(async_error(ErrorCode::io, "downstream flush threw")); }
    lock.lock();
    if (!failures_.empty() && failures_.front().sequence <= barrier) {
        auto error = std::move(failures_.front().error);
        failures_.erase(failures_.begin());
        return std::unexpected(std::move(error));
    }
    return {};
}

Result<void> AsyncSink::close(AsyncCloseMode mode) {
    bool on_worker = false;
    {
        std::lock_guard lock(mutex_);
        on_worker = !worker_done_ && std::this_thread::get_id() == worker_id_;
        if (!closing_) {
            closing_ = true;
            cancel_ = mode == AsyncCloseMode::cancel;
            if (cancel_) {
                stats_.dropped += queue_.size();
                if (!queue_.empty()) cancelled_from_ = queue_.front().sequence;
                queue_.clear();
            }
        }
    }
    changed_.notify_all(); space_.notify_all(); completed_.notify_all();
    if (on_worker)
        return std::unexpected(async_error(ErrorCode::cancelled, "close from async worker cannot join itself"));
    join_worker();
    std::lock_guard lock(mutex_);
    if (!failures_.empty()) return std::unexpected(failures_.front().error);
    return {};
}

AsyncStats AsyncSink::stats() const {
    std::lock_guard lock(mutex_);
    return stats_;
}

void AsyncSink::join_worker() noexcept {
    std::lock_guard join(join_mutex_);
    if (worker_.joinable()) worker_.join();
}

void AsyncSink::run() noexcept {
    for (;;) {
        Item item;
        {
            std::unique_lock lock(mutex_);
            changed_.wait(lock, [this] { return closing_ || !queue_.empty(); });
            if (queue_.empty() && closing_) break;
            item = std::move(queue_.front());
            queue_.pop_front();
        }
        space_.notify_all();
        bool delivered = false;
        try {
            auto result = [&] {
                std::lock_guard downstream_lock(downstream_mutex_);
                return downstream_->write(item.event);
            }();
            if (result) delivered = true;
            else {
                std::lock_guard lock(mutex_);
                failures_.push_back({item.sequence, result.error()});
            }
        } catch (...) {
            try { std::lock_guard lock(mutex_); failures_.push_back({item.sequence, async_error(ErrorCode::io, "downstream write threw")}); }
            catch (...) {}
        }
        {
            std::lock_guard lock(mutex_);
            if (delivered) ++stats_.delivered; else ++stats_.failed;
            completed_sequence_ = item.sequence;
        }
        completed_.notify_all();
    }
    {
        std::lock_guard lock(mutex_);
        worker_done_ = true;
    }
    completed_.notify_all(); space_.notify_all();
}

} // namespace cx::logging
