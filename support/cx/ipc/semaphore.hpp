// SPDX-License-Identifier: Apache-2.0
#pragma once
#include "endpoint.hpp"
#include <stop_token>

namespace cx::ipc {

// Named counting semaphore for cooperating local applications. The creating
// owner controls name lifetime. Opened instances retain their own handles.
class NamedSemaphore {
    struct Impl;
    std::unique_ptr<Impl> impl_;
    explicit NamedSemaphore(std::unique_ptr<Impl> impl);
public:
    NamedSemaphore();
    ~NamedSemaphore();
    NamedSemaphore(NamedSemaphore&&) noexcept;
    NamedSemaphore& operator=(NamedSemaphore&&) noexcept;
    NamedSemaphore(const NamedSemaphore&) = delete;
    NamedSemaphore& operator=(const NamedSemaphore&) = delete;
    static unsigned platform_maximum() noexcept;
    static Result<NamedSemaphore> create(std::string_view logical_name, unsigned initial,
                                         unsigned maximum);
    static Result<NamedSemaphore> open(std::string_view logical_name, unsigned maximum);
    // true acquired, false timeout. Cancellation produces interrupted.
    Result<bool> wait_for(std::chrono::milliseconds, std::stop_token = {});
    Result<void> post(unsigned count = 1);
    bool valid() const noexcept;
    void close() noexcept;
};

} // namespace cx::ipc
