// SPDX-License-Identifier: Apache-2.0
#include <cx/api/sse_resume_buffer.hpp>

#include <algorithm>
#include <utility>

namespace cx::api {

std::expected<void, SseResumeError> SseResumeBuffer::append(
    std::string id, cx::http::Event event) {
    if (capacity_ == 0) return std::unexpected(SseResumeError::zero_capacity);
    if (id.empty() || id.find_first_of(std::string_view("\r\n\0", 3)) != std::string::npos)
        return std::unexpected(SseResumeError::invalid_id);
    for (const auto& retained : events_) {
        if (retained.id == id)
            return std::unexpected(SseResumeError::duplicate_id);
    }
    event.id = std::move(id);
    events_.push_back(std::move(event));
    if (events_.size() > capacity_) events_.pop_front();
    return {};
}

SseReplay SseResumeBuffer::replay(std::optional<std::string_view> last_event_id) const {
    auto first = events_.begin();
    if (last_event_id) {
        first = std::find_if(events_.begin(), events_.end(), [&](const auto& event) {
            return event.id == *last_event_id;
        });
        if (first == events_.end()) return {SseResumeStatus::gap, {}};
        ++first;
    }
    return {SseResumeStatus::ready, {first, events_.end()}};
}

std::expected<SseProducer, SseResumeStatus> SseResumeBuffer::producer(
    std::optional<std::string_view> last_event_id) const {
    auto snapshot = replay(last_event_id);
    if (snapshot.status == SseResumeStatus::gap)
        return std::unexpected(SseResumeStatus::gap);
    return SseProducer([events = std::move(snapshot.events), index = std::size_t{0}]() mutable
                       -> SseEventResult {
        if (index == events.size()) return std::optional<cx::http::Event>{};
        return std::optional<cx::http::Event>(std::move(events[index++]));
    });
}

} // namespace cx::api
