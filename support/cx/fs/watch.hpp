#pragma once
// SPDX-License-Identifier: Apache-2.0
// Explicit-path, synchronous metadata polling. No traversal or content reads.
#ifndef CX_FS_BUILDING_MODULE
#include <cx/core/path.hpp>

#include <cstddef>
#include <cstdint>
#include <expected>
#include <filesystem>
#include <optional>
#include <stop_token>
#include <string_view>
#include <system_error>
#include <vector>
#endif

namespace cx::fs {

enum class WatchErrorCode : std::uint8_t {
    invalid_path,
    is_symlink,
    is_directory,
    entry_limit,
    native_error,
    status_unknown,
};

enum class WatchOperation : std::uint8_t { add, remove, poll };

class WatchError {
    WatchErrorCode code_;
    WatchOperation operation_;
    std::error_code native_error_;

  public:
    WatchError() = delete;
    constexpr WatchError(WatchErrorCode code, WatchOperation operation,
                         std::error_code native_error = {}) noexcept
        : code_(code), operation_(operation), native_error_(native_error) {}
    [[nodiscard]] constexpr WatchErrorCode code_id() const noexcept { return code_; }
    [[nodiscard]] constexpr WatchOperation operation_id() const noexcept { return operation_; }
    [[nodiscard]] constexpr std::string_view domain() const noexcept { return "cx.fs.watch"; }
    [[nodiscard]] constexpr std::string_view code() const noexcept {
        switch (code_) {
        case WatchErrorCode::invalid_path: return "cx.fs.watch.invalid_path";
        case WatchErrorCode::is_symlink: return "cx.fs.watch.is_symlink";
        case WatchErrorCode::is_directory: return "cx.fs.watch.is_directory";
        case WatchErrorCode::entry_limit: return "cx.fs.watch.entry_limit";
        case WatchErrorCode::native_error: return "cx.fs.watch.native_error";
        case WatchErrorCode::status_unknown: return "cx.fs.watch.status_unknown";
        }
        return "cx.fs.watch.unknown";
    }
    [[nodiscard]] constexpr std::string_view operation() const noexcept {
        switch (operation_) {
        case WatchOperation::add: return "WatchSet::add";
        case WatchOperation::remove: return "WatchSet::remove";
        case WatchOperation::poll: return "WatchSet::poll";
        }
        return "";
    }
    [[nodiscard]] const std::error_code &native_error() const noexcept { return native_error_; }
};

enum class WatchEventKind : std::uint8_t { created, modified, removed, error };

struct WatchEvent {
    Path path;
    WatchEventKind kind;
    std::optional<WatchError> error;
};

struct WatchOptions {
    std::size_t max_entries = 4096;
};

// Watches only paths explicitly added by the caller. Initial metadata is
// captured at add(); poll() compares type, size and write time. A failed
// observation emits an error event and leaves the previous state intact.
class WatchSet {
    struct Snapshot {
        std::filesystem::file_type type;
        std::uintmax_t size;
        std::filesystem::file_time_type modified;
    };
    struct Entry {
        Path path;
        Snapshot snapshot;
    };
    WatchOptions options_;
    std::vector<Entry> entries_;

    [[nodiscard]] static std::expected<Snapshot, WatchError> observe(const Path &, WatchOperation);

  public:
    explicit WatchSet(WatchOptions options = {}) : options_(options) {}
    WatchSet(const WatchSet &) = delete;
    WatchSet &operator=(const WatchSet &) = delete;
    WatchSet(WatchSet &&) noexcept = default;
    WatchSet &operator=(WatchSet &&) noexcept = default;

    [[nodiscard]] std::expected<void, WatchError> add(const Path &path);
    [[nodiscard]] std::expected<bool, WatchError> remove(const Path &path);
    [[nodiscard]] std::vector<WatchEvent> poll(std::stop_token stop = {});
    [[nodiscard]] std::size_t size() const noexcept { return entries_.size(); }
};

} // namespace cx::fs
