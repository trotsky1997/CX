// SPDX-License-Identifier: Apache-2.0
#pragma once

#include <cx/api/sse.hpp>

#include <cstddef>
#include <deque>
#include <expected>
#include <optional>
#include <string>
#include <string_view>
#include <vector>

namespace cx::api {

enum class SseResumeError { zero_capacity, invalid_id, duplicate_id };

enum class SseResumeStatus { ready, gap };

struct SseReplay {
    SseResumeStatus status = SseResumeStatus::ready;
    // An owning snapshot in emission order. A gap contains no events.
    std::vector<cx::http::Event> events;
};

// Caller-owned, single-threaded replay history. IDs are supplied by the caller
// and emitted in the SSE id field. Synchronize access externally if shared.
class SseResumeBuffer {
public:
    explicit SseResumeBuffer(std::size_t capacity) noexcept : capacity_(capacity) {}

    [[nodiscard]] std::size_t capacity() const noexcept { return capacity_; }
    [[nodiscard]] std::size_t size() const noexcept { return events_.size(); }
    [[nodiscard]] bool empty() const noexcept { return events_.empty(); }

    // Copies/moves the event into the buffer and replaces its id with id.
    // A full buffer evicts its oldest event after the new event is inserted.
    // IDs must be nonempty and unique among retained events. Callers should
    // avoid reusing IDs across the lifetime of a stream to prevent ambiguity.
    [[nodiscard]] std::expected<void, SseResumeError> append(
        std::string id, cx::http::Event event);

    // No cursor starts at the oldest retained event. A supplied cursor must
    // match a retained ID, including when the history is empty. Unknown or
    // evicted IDs produce a gap. The matching event itself is excluded.
    [[nodiscard]] SseReplay replay(std::optional<std::string_view> last_event_id = {}) const;

    // Owns its snapshot and remains valid after the buffer is changed or destroyed.
    // A gap is reported separately through replay(); no producer is returned for it.
    [[nodiscard]] std::expected<SseProducer, SseResumeStatus> producer(
        std::optional<std::string_view> last_event_id = {}) const;

    void clear() noexcept { events_.clear(); }

private:
    std::size_t capacity_;
    std::deque<cx::http::Event> events_;
};

} // namespace cx::api
