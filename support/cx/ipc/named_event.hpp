// SPDX-License-Identifier: Apache-2.0
#pragma once
#include "endpoint.hpp"
#include <stop_token>

namespace cx::ipc {
enum class EventReset { manual, automatic };

// A cooperative local named event. Manual events retain the signalled state
// until reset; automatic events release at most one waiter per signal.
// Opening peers must use the same reset mode as the creating owner.
class NamedEvent {
    struct Impl;
    std::unique_ptr<Impl> impl_;
    explicit NamedEvent(std::unique_ptr<Impl>);
public:
    NamedEvent();
    ~NamedEvent();
    NamedEvent(NamedEvent&&) noexcept;
    NamedEvent& operator=(NamedEvent&&) noexcept;
    NamedEvent(const NamedEvent&) = delete;
    NamedEvent& operator=(const NamedEvent&) = delete;
    static Result<NamedEvent> create(std::string_view logical_name, EventReset mode,
                                    bool initially_signalled = false);
    static Result<NamedEvent> open(std::string_view logical_name, EventReset mode);
    Result<void> signal();
    Result<void> reset();
    // A successful false is timeout; stop cancellation is interrupted.
    Result<bool> wait_for(std::chrono::milliseconds, std::stop_token = {});
    bool valid() const noexcept;
    void close() noexcept;
};
} // namespace cx::ipc
