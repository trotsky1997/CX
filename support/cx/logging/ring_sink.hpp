#pragma once
// SPDX-License-Identifier: Apache-2.0
#include "logger.hpp"

#include <cstddef>
#include <cstdint>
#include <mutex>
#include <vector>

namespace cx::logging {

struct RingSnapshot {
    // Keeps the recording identity alive across sink destruction/address reuse.
    std::shared_ptr<const void> source;
    std::uint64_t first_record = 0;
    std::uint64_t next_record = 0;
    std::vector<Event> events;
};

// Stores owning copies of the most recent Events. Once full, each successful
// write replaces the oldest retained Event. Snapshot order is oldest to newest.
class RingSink final : public Sink {
    const std::size_t capacity_;
    mutable std::mutex mutex_;
    std::vector<Event> events_;
    std::size_t next_ = 0;
    std::uint64_t overwritten_ = 0;
    std::uint64_t written_ = 0;
    std::shared_ptr<const void> source_ = std::make_shared<std::uint8_t>(0);
    [[nodiscard]] std::vector<Event> snapshot_locked() const;

public:
    explicit RingSink(std::size_t capacity);
    Result<void> write(const Event&) override;

    [[nodiscard]] std::vector<Event> snapshot() const;
    [[nodiscard]] RingSnapshot snapshot_with_cursor() const;
    [[nodiscard]] std::vector<Event> drain();
    void clear();
    [[nodiscard]] std::uint64_t overwritten() const;
    [[nodiscard]] std::size_t capacity() const noexcept { return capacity_; }
};

} // namespace cx::logging
