// SPDX-License-Identifier: Apache-2.0
#include "ring_cursor.hpp"

#include <algorithm>

namespace cx::logging {

RingCursor::Batch RingCursor::poll(const std::vector<Event>& snapshot, std::size_t limit) {
    Batch batch;
    if (snapshot.empty() || limit == 0) return batch;

    // Find the last observed identity. Sequence numbers need not be contiguous;
    // snapshot order is authoritative and retained events are compared by identity.
    std::size_t begin = 0;
    if (initialized_) {
        const auto found = std::find_if(snapshot.begin(), snapshot.end(), [this](const Event& e) {
            return e.sequence == last_sequence_;
        });
        if (found != snapshot.end()) {
            begin = static_cast<std::size_t>(found - snapshot.begin()) + 1;
        } else {
            batch.gap = true;
            // A detached event vector cannot tell whether any unread event was
            // lost. Report an unknown gap, not an invented dropped-event count.
            begin = 0;
        }
    }

    const auto end = begin + std::min(limit, snapshot.size() - begin);
    batch.events.assign(snapshot.begin() + static_cast<std::ptrdiff_t>(begin),
                        snapshot.begin() + static_cast<std::ptrdiff_t>(end));
    if (!batch.events.empty()) {
        initialized_ = true;
        last_sequence_ = batch.events.back().sequence;
    }
    return batch;
}

void RingCursor::follow(const RingSink& sink) {
    const auto snapshot = sink.snapshot_with_cursor();
    source_ = snapshot.source;
    next_record_ = snapshot.next_record;
    initialized_ = false;
    last_sequence_ = 0;
}

RingCursor::Batch RingCursor::poll(const RingSink& sink, std::size_t limit) {
    Batch batch;
    batch.dropped_known = true;
    if (!limit) return batch;
    auto snapshot = sink.snapshot_with_cursor();
    if (source_ != snapshot.source) {
        source_ = snapshot.source;
        next_record_ = snapshot.first_record;
    }
    if (next_record_ < snapshot.first_record) {
        batch.gap = true;
        batch.dropped = snapshot.first_record - next_record_;
        next_record_ = snapshot.first_record;
    }
    const auto begin = static_cast<std::size_t>(next_record_ - snapshot.first_record);
    const auto count = std::min(limit, snapshot.events.size() - begin);
    batch.events.assign(snapshot.events.begin() + static_cast<std::ptrdiff_t>(begin),
                        snapshot.events.begin() + static_cast<std::ptrdiff_t>(begin + count));
    next_record_ += count;
    return batch;
}

} // namespace cx::logging
