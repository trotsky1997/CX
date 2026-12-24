#pragma once
// SPDX-License-Identifier: Apache-2.0
#include "logger.hpp"

#include <chrono>
#include <condition_variable>
#include <cstddef>
#include <cstdint>
#include <deque>
#include <memory>
#include <mutex>
#include <thread>
#include <vector>

namespace cx::logging {

enum class AsyncOverflow { reject, drop_newest, block };
enum class AsyncCloseMode { drain, cancel };

struct AsyncOptions {
    std::size_t capacity = 256;
    AsyncOverflow overflow = AsyncOverflow::reject;
};

struct AsyncStats {
    std::uint64_t accepted = 0;
    std::uint64_t delivered = 0;
    std::uint64_t failed = 0;
    std::uint64_t dropped = 0;
};

struct AsyncWrite {
    bool accepted = false;
    bool dropped = false;
    std::uint64_t sequence = 0;
    std::vector<Error> failures;
};

// A single worker preserves submission FIFO. The caller owns the sink and must
// not destroy it from a callback running on this sink's worker thread.
class AsyncSink final : public Sink {
    struct Item {
        Event event;
        std::uint64_t sequence;
    };
    std::shared_ptr<Sink> downstream_;
    const std::size_t capacity_;
    const AsyncOverflow overflow_;
    mutable std::mutex mutex_;
    std::condition_variable changed_;
    std::condition_variable space_;
    std::condition_variable completed_;
    std::deque<Item> queue_;
    std::thread worker_;
    std::uint64_t next_sequence_ = 0;
    std::uint64_t completed_sequence_ = 0;
    AsyncStats stats_;
    bool closing_ = false;
    bool cancel_ = false;
    bool worker_done_ = false;
    std::vector<Error> failures_;

    void run() noexcept;
    void join_worker() noexcept;

public:
    explicit AsyncSink(std::shared_ptr<Sink> downstream, AsyncOptions options = {});
    ~AsyncSink() override;
    AsyncSink(const AsyncSink&) = delete;
    AsyncSink& operator=(const AsyncSink&) = delete;

    // Sink::write reports queue admission only. Use submit() for explicit
    // accepted/dropped status and flush() to observe downstream failures.
    Result<void> write(const Event&) override;
    Result<AsyncWrite> submit(const Event&);
    Result<void> flush() override;
    Result<void> close(AsyncCloseMode mode = AsyncCloseMode::drain);
    [[nodiscard]] AsyncStats stats() const;
};

} // namespace cx::logging
