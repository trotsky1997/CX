#pragma once
// SPDX-License-Identifier: Apache-2.0
#include "logger.hpp"

#include <cstddef>
#include <cstdint>
#include <memory>
#include <mutex>
#include <vector>

namespace cx::logging {

// Owns its children. Child callbacks run in insertion order without holding the
// fanout mutex. Concurrent operations are serialized by operation_mutex_.
// Child failures, including callback exceptions, do not stop later deliveries.
// Callbacks must not recursively invoke or modify this fanout.
class FanoutSink final : public Sink {
public:
    using SinkId = std::uint64_t;
    struct WriteResult {
        std::size_t delivered = 0;
        std::vector<Error> failures;
    };
    struct FlushResult {
        std::size_t flushed = 0;
        std::vector<Error> failures;
    };

private:
    struct Child {
        SinkId id;
        std::shared_ptr<Sink> sink;
    };
    const std::size_t capacity_;
    mutable std::mutex mutex_;
    std::mutex operation_mutex_;
    std::vector<Child> children_;
    SinkId next_id_ = 1;

public:
    explicit FanoutSink(std::size_t capacity);
    FanoutSink(const FanoutSink&) = delete;
    FanoutSink& operator=(const FanoutSink&) = delete;

    Result<SinkId> add(std::shared_ptr<Sink> sink);
    bool remove(SinkId id);
    [[nodiscard]] std::size_t size() const;
    [[nodiscard]] std::size_t capacity() const noexcept { return capacity_; }

    Result<void> write(const Event&) override;
    Result<void> flush() override;
    [[nodiscard]] WriteResult write_all(const Event&);
    [[nodiscard]] FlushResult flush_all();
};

} // namespace cx::logging
