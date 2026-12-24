// SPDX-License-Identifier: Apache-2.0
#pragma once
#include "endpoint.hpp"
#include <chrono>
#include <filesystem>
#include <stop_token>
#include <string_view>
#include <memory>

namespace cx::ipc {

enum class FileLockMode { shared, exclusive };

// Owns an advisory lock on a caller-selected local lockfile. The lockfile is
// only opened for locking; its contents are never read, written, truncated,
// or deleted. This coordinates only cooperating project-owned processes.
class FileLock {
    struct Impl;
    std::unique_ptr<Impl> impl_;
    explicit FileLock(std::unique_ptr<Impl>) noexcept;
public:
    FileLock() noexcept;
    ~FileLock();
    FileLock(FileLock&&) noexcept;
    FileLock& operator=(FileLock&&) noexcept;
    FileLock(const FileLock&) = delete;
    FileLock& operator=(const FileLock&) = delete;

    // Returns true when acquired, false on timeout, or interrupted on cancel.
    // Negative timeouts are invalid_endpoint. Windows UNC/device paths are
    // rejected; callers must supply a local native filesystem path.
    static Result<bool> acquire(FileLock& destination, const std::filesystem::path& path,
                                FileLockMode mode, std::chrono::milliseconds timeout,
                                std::stop_token stop = {});
    [[nodiscard]] bool owns_lock() const noexcept;
    void close() noexcept;
};

} // namespace cx::ipc
