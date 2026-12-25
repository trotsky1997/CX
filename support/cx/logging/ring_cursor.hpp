// SPDX-License-Identifier: Apache-2.0
#pragma once
#include "ring_sink.hpp"

#include <cstddef>
#include <cstdint>
#include <vector>

namespace cx::logging {

// Incrementally copies events from successive oldest-to-newest RingSink snapshots.
// The normal sink overload uses the sink's own recording position, independent
// of per-logger Event.sequence. Returned events are owning copies.
class RingCursor {
public:
    struct Batch {
        std::vector<Event> events;
        // Exact number of unread records lost when dropped_known is true.
        std::uint64_t dropped = 0;
        bool gap = false;
        bool dropped_known = false;
    };

private:
    bool initialized_ = false;
    std::uint64_t last_sequence_ = 0;
    std::shared_ptr<const void> source_;
    std::uint64_t next_record_ = 0;

public:
    // Detached vectors require stable, unique Event.sequence values. A missing
    // anchor reports a gap with unknown loss; prefer poll(RingSink, limit).
    [[nodiscard]] Batch poll(const std::vector<Event>& snapshot, std::size_t limit);
    [[nodiscard]] Batch poll(const RingSink& sink, std::size_t limit);
    // Bind to the sink's current recording tail, intentionally skipping all
    // records already written. Subsequent poll(sink, ...) sees later records
    // and reports any unread records lost after this boundary.
    void follow(const RingSink& sink);
    void clear() noexcept {
        initialized_ = false; last_sequence_ = 0; source_.reset(); next_record_ = 0;
    }
};

} // namespace cx::logging
