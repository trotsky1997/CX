#pragma once
// SPDX-License-Identifier: Apache-2.0
// Explicit native durability operations for an existing path. These functions
// open the current path target and request an OS flush; they do not pin a prior
// snapshot or prove an atomic commit.
#ifndef CX_FS_BUILDING_MODULE
#include <cx/core/path.hpp>
#include <cstdint>
#include <string_view>
#endif

namespace cx::fs {

enum class DurableOperation : std::uint8_t {
    sync_file,
    sync_directory,
};

// Native error code is the value returned by GetLastError() on Windows or
// errno on POSIX. A zero code is used for an explicit unsupported operation.
class DurableError {
    DurableOperation operation_;
    std::uint32_t native_code_;
    bool unsupported_;

  public:
    DurableError() = delete;
    constexpr DurableError(DurableOperation operation, std::uint32_t native_code,
                           bool unsupported = false) noexcept
        : operation_(operation), native_code_(native_code), unsupported_(unsupported) {}

    [[nodiscard]] constexpr DurableOperation operation_id() const noexcept { return operation_; }
    [[nodiscard]] constexpr std::uint32_t native_code() const noexcept { return native_code_; }
    [[nodiscard]] constexpr bool unsupported() const noexcept { return unsupported_; }
    [[nodiscard]] constexpr std::string_view domain() const noexcept { return "cx.fs.durable"; }
    [[nodiscard]] constexpr std::string_view code() const noexcept {
        return unsupported_ ? "cx.fs.durable.unsupported_directory_flush"
                            : (operation_ == DurableOperation::sync_file
                                   ? "cx.fs.durable.file_sync_failed"
                                   : "cx.fs.durable.directory_sync_failed");
    }
    [[nodiscard]] constexpr std::string_view operation() const noexcept {
        return operation_ == DurableOperation::sync_file ? "sync_file" : "sync_directory";
    }
    [[nodiscard]] constexpr std::string_view message() const noexcept {
        return unsupported_ ? "Directory durability flush is unsupported on this platform"
                            : (operation_ == DurableOperation::sync_file
                                   ? "Failed to synchronize file data"
                                   : "Failed to synchronize directory metadata");
    }
    constexpr bool operator==(const DurableError &) const noexcept = default;
};

// Opens and synchronizes the current file named by path. The call does not
// read or hash file contents. Success indicates only that the platform flush
// API succeeded for the handle opened during this call.
[[nodiscard]] Result<void, DurableError> sync_file(const Path &path);

// Opens and synchronizes the current directory named by path. Platforms that
// cannot provide this operation report DurableError::unsupported().
[[nodiscard]] Result<void, DurableError> sync_directory(const Path &path);

} // namespace cx::fs
