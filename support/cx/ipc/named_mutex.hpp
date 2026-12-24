// SPDX-License-Identifier: Apache-2.0
#pragma once
#include "endpoint.hpp"

namespace cx::ipc {

// acquired_after_owner_exit gives the caller ownership with the underlying
// primitive restored to an acquirable state. Protected application data may
// need recovery by that caller while it holds the mutex.
enum class MutexAcquire { acquired, acquired_after_owner_exit, timeout };

// Cooperative, process-shared mutex with an explicit current-user name.
// A successful acquisition must be released by the acquiring thread. Each
// instance owns a single acquisition, and instances move on the owning thread.
class NamedMutex {
    struct Impl;
    std::unique_ptr<Impl> impl_;
    explicit NamedMutex(std::unique_ptr<Impl>);
public:
    NamedMutex();
    ~NamedMutex();
    NamedMutex(NamedMutex&&) noexcept;
    NamedMutex& operator=(NamedMutex&&) noexcept;
    NamedMutex(const NamedMutex&) = delete;
    NamedMutex& operator=(const NamedMutex&) = delete;

    static Result<NamedMutex> create(std::string_view logical_name);
    static Result<NamedMutex> open(std::string_view logical_name);
    Result<MutexAcquire> lock_for(std::chrono::milliseconds, std::stop_token = {});
    Result<void> unlock();
    bool owns_lock() const noexcept;
    bool valid() const noexcept;
    void close() noexcept;
};
} // namespace cx::ipc
