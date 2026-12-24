// SPDX-License-Identifier: Apache-2.0
#pragma once

#include "named_event.hpp"
#include <chrono>
#include <cstddef>
#include <cstdint>
#include <expected>
#include <optional>
#include <stop_token>
#include <type_traits>
#include <utility>
#include <variant>
#include <vector>

namespace cx::ipc {

using MailboxEventId = std::uint64_t;
using MailboxEventWaitError = std::remove_cvref_t<decltype(
    std::declval<NamedEvent&>().wait_for(std::chrono::milliseconds{}).error())>;

enum class MailboxEventWaitFault {
    invalid_event,
    duplicate_id,
    capacity_exceeded,
    empty_set,
    cancelled
};

struct MailboxEventSourceError {
    MailboxEventId id;
    MailboxEventWaitError error;
};
using MailboxEventWaitFailure = std::variant<MailboxEventWaitFault, MailboxEventSourceError>;
template<class T>
using MailboxEventWaitResult = std::expected<T, MailboxEventWaitFailure>;

// Owns local notification handles. Each ID identifies one caller-owned source.
// Operations on the set are serialized by the caller. Do not move or destroy
// the set during a wait. Automatic-reset events are recommended for notifications.
class MailboxEventWaitSet {
public:
    using Clock = std::chrono::steady_clock;
    static constexpr std::size_t maximum_sources = 64;

    MailboxEventWaitSet() = default;
    MailboxEventWaitSet(const MailboxEventWaitSet&) = delete;
    MailboxEventWaitSet& operator=(const MailboxEventWaitSet&) = delete;
    MailboxEventWaitSet(MailboxEventWaitSet&&) noexcept = default;
    MailboxEventWaitSet& operator=(MailboxEventWaitSet&&) noexcept = default;

    // Transfers ownership on success. On failure the supplied handle is intact.
    MailboxEventWaitResult<void> add(MailboxEventId id, NamedEvent&& event);
    bool remove(MailboxEventId id);
    void clear() noexcept;
    std::size_t size() const noexcept { return sources_.size(); }

    // Returns the signalled source ID, or an empty optional on timeout.
    // A past deadline still permits one nonblocking scan. Cancellation takes
    // precedence over scanning. An empty set is a configuration error.
    MailboxEventWaitResult<std::optional<MailboxEventId>> wait_until(
        Clock::time_point deadline, std::stop_token stop = {});

private:
    struct Source {
        MailboxEventId id;
        NamedEvent event;
    };
    std::vector<Source> sources_;
    std::size_t next_ = 0;
};

} // namespace cx::ipc
