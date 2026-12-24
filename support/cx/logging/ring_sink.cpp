// SPDX-License-Identifier: Apache-2.0
#include "ring_sink.hpp"

#include <algorithm>
#include <new>
#include <limits>
#include <utility>

namespace cx::logging {

RingSink::RingSink(std::size_t capacity) : capacity_(capacity) {
    events_.reserve(capacity);
}

Result<void> RingSink::write(const Event& event) {
    std::lock_guard lock(mutex_);
    if (capacity_ == 0)
        return std::unexpected(Error{ErrorCode::limit, "ring sink capacity is zero"});
    if (written_ == std::numeric_limits<std::uint64_t>::max())
        return std::unexpected(Error{ErrorCode::limit, "ring sink recording identity exhausted"});

    try {
        Event owned = event;
        if (events_.size() < capacity_) {
            events_.push_back(std::move(owned));
        } else {
            events_[next_] = std::move(owned);
            next_ = (next_ + 1) % capacity_;
            ++overwritten_;
        }
        ++written_;
    } catch (const std::bad_alloc&) {
        return std::unexpected(Error{ErrorCode::allocation, "ring sink allocation failed"});
    }
    return {};
}

std::vector<Event> RingSink::snapshot() const {
    std::lock_guard lock(mutex_);
    return snapshot_locked();
}

RingSnapshot RingSink::snapshot_with_cursor() const {
    std::lock_guard lock(mutex_);
    return RingSnapshot{source_, written_ - events_.size(), written_, snapshot_locked()};
}

std::vector<Event> RingSink::snapshot_locked() const {
    std::vector<Event> result;
    result.reserve(events_.size());
    if (events_.size() < capacity_) {
        result = events_;
        return result;
    }
    result.insert(result.end(), events_.begin() + static_cast<std::ptrdiff_t>(next_), events_.end());
    result.insert(result.end(), events_.begin(), events_.begin() + static_cast<std::ptrdiff_t>(next_));
    return result;
}

std::vector<Event> RingSink::drain() {
    std::lock_guard lock(mutex_);
    std::vector<Event> result;
    result.reserve(events_.size());
    if (!events_.empty()) {
        if (events_.size() < capacity_) {
            result = std::move(events_);
            events_.clear();
        } else {
            result.insert(result.end(), events_.begin() + static_cast<std::ptrdiff_t>(next_), events_.end());
            result.insert(result.end(), events_.begin(), events_.begin() + static_cast<std::ptrdiff_t>(next_));
            events_.clear();
        }
    }
    next_ = 0;
    return result;
}

void RingSink::clear() {
    std::lock_guard lock(mutex_);
    events_.clear();
    next_ = 0;
}

std::uint64_t RingSink::overwritten() const {
    std::lock_guard lock(mutex_);
    return overwritten_;
}

} // namespace cx::logging
