// SPDX-License-Identifier: Apache-2.0
#include "mailbox_event_wait_set.hpp"

#include <algorithm>

namespace cx::ipc {
namespace {
std::unexpected<MailboxEventWaitFailure> wait_fault(MailboxEventWaitFault fault) {
    return std::unexpected(MailboxEventWaitFailure{fault});
}
}

MailboxEventWaitResult<void> MailboxEventWaitSet::add(MailboxEventId id, NamedEvent&& event) {
    if (!event.valid()) return wait_fault(MailboxEventWaitFault::invalid_event);
    if (std::any_of(sources_.begin(), sources_.end(),
                    [id](const Source& source) { return source.id == id; }))
        return wait_fault(MailboxEventWaitFault::duplicate_id);
    if (sources_.size() == maximum_sources)
        return wait_fault(MailboxEventWaitFault::capacity_exceeded);
    // Allocate before moving the handle so allocation failure preserves it.
    if (sources_.capacity() == sources_.size()) sources_.reserve(maximum_sources);
    sources_.push_back(Source{id, std::move(event)});
    return {};
}

bool MailboxEventWaitSet::remove(MailboxEventId id) {
    auto it = std::find_if(sources_.begin(), sources_.end(),
                           [id](const Source& source) { return source.id == id; });
    if (it == sources_.end()) return false;
    const auto index = static_cast<std::size_t>(it - sources_.begin());
    sources_.erase(it);
    if (index < next_) --next_;
    if (next_ >= sources_.size()) next_ = 0;
    return true;
}

void MailboxEventWaitSet::clear() noexcept {
    sources_.clear();
    next_ = 0;
}

MailboxEventWaitResult<std::optional<MailboxEventId>> MailboxEventWaitSet::wait_until(
    Clock::time_point deadline, std::stop_token stop) {
    using namespace std::chrono;
    if (stop.stop_requested()) return wait_fault(MailboxEventWaitFault::cancelled);
    if (sources_.empty()) return wait_fault(MailboxEventWaitFault::empty_set);

    const auto count = sources_.size();
    // Portable NamedEvent has no wait-any operation. Scan without blocking,
    // then wait briefly on a rotating source before scanning again.
    constexpr auto quantum = milliseconds{10};
    auto probe = [&](std::size_t index, milliseconds duration)
        -> MailboxEventWaitResult<std::optional<MailboxEventId>> {
        if (stop.stop_requested()) return wait_fault(MailboxEventWaitFault::cancelled);
        auto& source = sources_[index];
        auto ready = source.event.wait_for(duration, stop);
        if (!ready) {
            if (stop.stop_requested()) return wait_fault(MailboxEventWaitFault::cancelled);
            return std::unexpected(MailboxEventWaitFailure{
                MailboxEventSourceError{source.id, std::move(ready.error())}});
        }
        if (*ready) {
            next_ = (index + 1) % count;
            return std::optional<MailboxEventId>{source.id};
        }
        return std::optional<MailboxEventId>{};
    };

    for (;;) {
        const auto start = next_;
        for (std::size_t offset = 0; offset < count; ++offset) {
            auto result = probe((start + offset) % count, milliseconds{0});
            if (!result || result->has_value()) return result;
        }
        if (stop.stop_requested()) return wait_fault(MailboxEventWaitFault::cancelled);
        const auto now = Clock::now();
        if (now >= deadline) return std::optional<MailboxEventId>{};
        // Bound before subtracting to avoid overflow for distant deadlines.
        const auto cap = Clock::time_point::max() - quantum;
        const auto slice_end = now > cap ? Clock::time_point::max() : now + quantum;
        const auto end = std::min(deadline, slice_end);
        const auto duration = ceil<milliseconds>(end - now);
        auto result = probe(start, duration);
        if (!result || result->has_value()) return result;
        next_ = (start + 1) % count;
    }
}

} // namespace cx::ipc
