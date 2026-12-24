// SPDX-License-Identifier: Apache-2.0
#pragma once
#include "endpoint.hpp"
#include <stop_token>

namespace cx::ipc {

// Cooperative, same-user, process-shared countdown latch. The creator owns
// the named resources and controls their name lifetime; opened instances keep
// independent handles. Destroying the creator while peers still use the latch
// is unsupported. A process crash does not restore a count or recover a
// partially completed operation.
class NamedLatch {
    struct Impl;
    std::unique_ptr<Impl> impl_;
    explicit NamedLatch(std::unique_ptr<Impl>);
public:
    NamedLatch();
    ~NamedLatch();
    NamedLatch(NamedLatch&&) noexcept;
    NamedLatch& operator=(NamedLatch&&) noexcept;
    NamedLatch(const NamedLatch&) = delete;
    NamedLatch& operator=(const NamedLatch&) = delete;

    static Result<NamedLatch> create(std::string_view logical_name, std::uint32_t initial_count);
    static Result<NamedLatch> open(std::string_view logical_name);
    // Subtracts at most the remaining count; count never underflows.
    Result<void> count_down(std::uint32_t n = 1);
    // A successful false is timeout; stop cancellation is interrupted.
    Result<bool> wait_for(std::chrono::milliseconds, std::stop_token = {});
    Result<std::uint32_t> count() const;
    bool valid() const noexcept;
    void close() noexcept;
};

} // namespace cx::ipc
