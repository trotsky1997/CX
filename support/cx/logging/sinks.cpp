// SPDX-License-Identifier: Apache-2.0
#include "sinks.hpp"

#include <ostream>
#include <string>
#include <utility>

namespace cx::logging {

StreamSink::StreamSink(std::ostream& stream, Format format)
    : stream_(stream), format_(format) {}

Result<void> StreamSink::write(const Event& event) {
    std::lock_guard lock(mutex_);
    auto formatted = format_event(event, format_);
    if (!formatted) return std::unexpected(formatted.error());

    try {
        stream_.write(formatted->data(), static_cast<std::streamsize>(formatted->size()));
    } catch (...) {
        return std::unexpected(Error{ErrorCode::io, "stream write failed"});
    }
    if (!stream_) return std::unexpected(Error{ErrorCode::io, "stream write failed"});
    return {};
}

Result<void> StreamSink::flush() {
    std::lock_guard lock(mutex_);
    try {
        stream_.flush();
    } catch (...) {
        return std::unexpected(Error{ErrorCode::io, "stream flush failed"});
    }
    if (!stream_) return std::unexpected(Error{ErrorCode::io, "stream flush failed"});
    return {};
}

MemorySink::MemorySink(std::size_t capacity) : capacity_(capacity) {
    events_.reserve(capacity);
}

Result<void> MemorySink::write(const Event& event) {
    std::lock_guard lock(mutex_);
    if (events_.size() >= capacity_)
        return std::unexpected(Error{ErrorCode::limit, "memory sink capacity reached"});
    try {
        events_.push_back(event);
    } catch (const std::bad_alloc&) {
        return std::unexpected(Error{ErrorCode::allocation, "memory sink allocation failed"});
    }
    return {};
}

std::vector<Event> MemorySink::snapshot() const {
    std::lock_guard lock(mutex_);
    return events_;
}

void MemorySink::clear() {
    std::lock_guard lock(mutex_);
    events_.clear();
}

} // namespace cx::logging
