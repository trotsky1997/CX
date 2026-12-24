#pragma once
// SPDX-License-Identifier: Apache-2.0
#include "logger.hpp"
#include "format.hpp"

#include <cstddef>
#include <iosfwd>
#include <mutex>
#include <vector>

namespace cx::logging {

// Borrows stream for this sink's lifetime. Writes and flushes are serialized.
class StreamSink final : public Sink {
    std::ostream& stream_;
    Format format_;
    std::mutex mutex_;

public:
    explicit StreamSink(std::ostream& stream, Format format);
    Result<void> write(const Event&) override;
    Result<void> flush() override;
};

// Stores owning Event copies up to capacity. A full sink rejects writes.
class MemorySink final : public Sink {
    const std::size_t capacity_;
    mutable std::mutex mutex_;
    std::vector<Event> events_;

public:
    explicit MemorySink(std::size_t capacity);
    Result<void> write(const Event&) override;
    [[nodiscard]] std::vector<Event> snapshot() const;
    void clear();
};

} // namespace cx::logging
