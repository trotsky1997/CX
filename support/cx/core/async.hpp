#pragma once
// SPDX-License-Identifier: Apache-2.0
#include "io.hpp"
#include <condition_variable>
#include <deque>
#include <future>
#include <memory>
#include <mutex>
#include <thread>

namespace cx::core::async {
template<class T>
class Channel {
    static_assert(std::is_nothrow_move_constructible_v<T>);
    const std::size_t capacity_;
    std::mutex mutex_;
    std::condition_variable_any changed_;
    std::deque<T> queue_;
    bool closed_ = false;

    template<class Ready>
    Result<void> wait(std::unique_lock<std::mutex>& lock, Control ctl, Ready ready) {
        const bool available = ctl.deadline
            ? changed_.wait_until(lock, ctl.stop, *ctl.deadline, ready)
            : changed_.wait(lock, ctl.stop, ready);
        if (!available)
            return std::unexpected(Error{ctl.stop.stop_requested() ? Errc::cancelled : Errc::timeout});
        return ctl.check();
    }
public:
    explicit Channel(std::size_t capacity) : capacity_(capacity), closed_(capacity == 0) {}
    void close() {
        std::lock_guard lock(mutex_);
        closed_ = true;
        changed_.notify_all();
    }
    [[nodiscard]] Result<void> send(T value, Control ctl = {}) {
        std::unique_lock lock(mutex_);
        auto ok = wait(lock, ctl, [&] { return closed_ || queue_.size() < capacity_; });
        if (!ok) return ok;
        if (closed_) return std::unexpected(Error{Errc::closed});
        queue_.push_back(std::move(value));
        changed_.notify_all();
        return {};
    }
    [[nodiscard]] Result<T> receive(Control ctl = {}) {
        std::unique_lock lock(mutex_);
        auto ok = wait(lock, ctl, [&] { return closed_ || !queue_.empty(); });
        if (!ok) return std::unexpected(ok.error());
        if (queue_.empty()) return std::unexpected(Error{Errc::closed});
        T value(std::move(queue_.front()));
        queue_.pop_front();
        changed_.notify_all();
        return value;
    }
};

// Single owner. Calls to start/join are serialized by the owner.
// request_stop may also be called by a worker. No detached threads.
class TaskGroup {
    std::stop_source stop_;
    std::vector<std::jthread> threads_;
    std::atomic<bool> failed_{false};
    bool joined_ = false;
    std::size_t limit_;
public:
    explicit TaskGroup(std::size_t limit = 8) : limit_(limit) {}
    TaskGroup(const TaskGroup&) = delete;
    void request_stop() noexcept { stop_.request_stop(); }
    template<class F> requires std::invocable<F&, std::stop_token>
    [[nodiscard]] Result<void> start(F fn) {
        if (joined_ || stop_.stop_requested()) return std::unexpected(Error{Errc::closed});
        if (threads_.size() >= limit_) return std::unexpected(Error{Errc::exhausted});
        try {
            threads_.emplace_back([this, work = std::move(fn)]() mutable {
                try { work(stop_.get_token()); }
                catch (...) { failed_ = true; request_stop(); }
            });
        } catch (const std::system_error& e) {
            return std::unexpected(Error{Errc::failed, e.code().value()});
        }
        return {};
    }
    [[nodiscard]] Result<void> join() {
        joined_ = true;
        for (auto& t : threads_) if (t.joinable()) t.join();
        if (failed_) return std::unexpected(Error{Errc::failed});
        return {};
    }
    ~TaskGroup() { request_stop(); (void)join(); }
};
using Executor = TaskGroup;

template<class T>
class Task {
    std::future<T> value_;
public:
    explicit Task(std::future<T> f) : value_(std::move(f)) {}
    [[nodiscard]] T wait() && {
        if (!value_.valid()) throw std::future_error(std::future_errc::no_state);
        return value_.get();
    }
};

// Only owned sources cross this asynchronous boundary.
template<class Source> requires (std::same_as<Source,Bytes> || std::same_as<Source,Input>)
[[nodiscard]] Task<Written> write(Executor& owner, Path path, Source source, WriteOptions options = {}) {
    auto answer = std::make_shared<std::promise<Written>>();
    auto future = answer->get_future();
    auto started = owner.start([answer, path = std::move(path), data = std::move(source), options]
                               (std::stop_token parent) mutable {
        try {
            std::stop_source either;
            std::stop_callback on_cancel(options.control.stop, [&] { either.request_stop(); });
            std::stop_callback on_exit(parent, [&] { either.request_stop(); });
            auto opts = options;
            opts.control.stop = either.get_token();
            answer->set_value(core::write(path, std::move(data), opts));
        } catch (...) {
            answer->set_exception(std::current_exception());
            throw;
        }
    });
    if (!started) answer->set_value(detail::failure(started.error()));
    return Task<Written>(std::move(future));
}
} // namespace cx::core::async
