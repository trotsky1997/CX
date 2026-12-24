#pragma once
// SPDX-License-Identifier: Apache-2.0
// Explicit local multi-file publication transaction over per-file
// same-directory atomic replacement. Does NOT claim OS-wide atomic multi-file
// semantics or OS disk durability (no fsync / FlushFileBuffers).
#ifndef CX_FS_BUILDING_MODULE
#include <cx/fs/atomic.hpp>

#include <cstddef>
#include <cstdint>
#include <optional>
#include <span>
#include <string_view>
#include <vector>
#endif

namespace cx::fs {

enum class TransactionState : std::uint8_t {
    building,
    prepared,
    committed,
    cancelled,
    failed,
};

enum class TransactionEntryStatus : std::uint8_t {
    pending,
    prepared,
    stage_failed,
    committed,
    commit_failed,
    cancelled,
    aborted,
};

enum class TransactionOperation : std::uint8_t {
    invalid_state,
    invalid_destination,
    duplicate_destination,
    temp_path,
    temp_open,
    temp_write,
    temp_flush,
    temp_close,
    commit,
    cleanup,
};

// Per-entry outcome in a transaction report. Retains destination and optional
// transaction-owned staging path along with any typed failure and cleanup state.
struct TransactionEntryReport {
    std::size_t index = 0;
    Path destination;
    std::optional<Path> staging_path{};
    TransactionEntryStatus status = TransactionEntryStatus::pending;
    std::size_t staged_bytes = 0;
    std::optional<PathError> path_error{};
    std::optional<detail::AtomicNativeError> native_error{};
    std::optional<int> io_errno{};
    std::optional<detail::AtomicNativeError> cleanup_error{};
    bool temp_cleaned = false;
};

// Structured summary across all entries in a transaction.
struct TransactionReport {
    TransactionState state = TransactionState::building;
    std::size_t total_entries = 0;
    std::size_t prepared_count = 0;
    std::size_t committed_count = 0;
    std::size_t uncommitted_count = 0;
    std::size_t cleaned_temp_count = 0;
    std::size_t cleanup_failure_count = 0;
    std::optional<std::size_t> failed_index{};
    std::vector<TransactionEntryReport> entries{};
};

// Typed error carrying the failed operation, optional failing entry index,
// typed cause, and the full structured partial report.
struct TransactionError {
    TransactionOperation operation = TransactionOperation::invalid_state;
    std::optional<std::size_t> entry_index{};
    std::optional<PathError> path_error{};
    std::optional<detail::AtomicNativeError> native_error{};
    std::optional<int> io_errno{};
    TransactionReport report{};

    [[nodiscard]] constexpr std::string_view domain() const noexcept {
        return "cx.fs.file_transaction";
    }

    [[nodiscard]] constexpr std::string_view code() const noexcept {
        switch (operation) {
        case TransactionOperation::invalid_state:
            return "cx.fs.file_transaction.invalid_state";
        case TransactionOperation::invalid_destination:
            return "cx.fs.file_transaction.invalid_destination";
        case TransactionOperation::duplicate_destination:
            return "cx.fs.file_transaction.duplicate_destination";
        case TransactionOperation::temp_path:
            return "cx.fs.file_transaction.temp_path_failed";
        case TransactionOperation::temp_open:
            return "cx.fs.file_transaction.temp_open_failed";
        case TransactionOperation::temp_write:
            return "cx.fs.file_transaction.temp_write_failed";
        case TransactionOperation::temp_flush:
            return "cx.fs.file_transaction.temp_flush_failed";
        case TransactionOperation::temp_close:
            return "cx.fs.file_transaction.temp_close_failed";
        case TransactionOperation::commit:
            return "cx.fs.file_transaction.commit_failed";
        case TransactionOperation::cleanup:
            return "cx.fs.file_transaction.cleanup_failed";
        }
        return "cx.fs.file_transaction.unknown";
    }

    [[nodiscard]] constexpr std::string_view message() const noexcept {
        switch (operation) {
        case TransactionOperation::invalid_state:
            return "Operation is invalid for the current file transaction state";
        case TransactionOperation::invalid_destination:
            return "Transaction destination path has no valid filename";
        case TransactionOperation::duplicate_destination:
            return "Transaction already contains the specified destination path";
        case TransactionOperation::temp_path:
            return "Failed to construct a staging temporary file path";
        case TransactionOperation::temp_open:
            return "Failed to create an exclusive staging temporary file";
        case TransactionOperation::temp_write:
            return "Failed to write staged bytes to the temporary file";
        case TransactionOperation::temp_flush:
            return "Failed to flush staged bytes to the temporary file";
        case TransactionOperation::temp_close:
            return "Failed to close the staging temporary file";
        case TransactionOperation::commit:
            return "Failed to commit one or more staged files to their destinations";
        case TransactionOperation::cleanup:
            return "Failed to remove one or more transaction-owned temporary files";
        }
        return "Unknown file transaction error";
    }
};

// Explicit two-phase local multi-file publication transaction:
// 1. Caller registers destination paths and payloads via add().
// 2. prepare() creates, writes, flushes, and closes exclusive staging files
//    owned by the transaction in each destination's parent directory.
// 3. Before commit(), cancel() (or destruction) removes only the temporary
//    files created and still owned by this transaction.
// 4. commit() replaces each destination sequentially via
//    detail::atomic_replace_native(). Per-file replacement is same-directory
//    atomic, NOT OS-wide multi-file atomic: if entry i fails during commit(),
//    entries 0..i-1 remain committed, entries i..n-1 remain uncommitted,
//    remaining transaction-owned staging files are best-effort cleaned up,
//    and a structured partial report is returned in TransactionError.
class FileTransaction {
    struct Entry {
        Path destination;
        std::vector<std::byte> payload{};
        std::optional<Path> staging_path{};
        TransactionEntryStatus status = TransactionEntryStatus::pending;
        std::size_t staged_bytes = 0;
        bool temp_owned = false;
        bool temp_cleaned = false;
        std::optional<PathError> path_error{};
        std::optional<detail::AtomicNativeError> native_error{};
        std::optional<int> io_errno{};
        std::optional<detail::AtomicNativeError> cleanup_error{};
    };

    TransactionState state_ = TransactionState::building;
    std::vector<Entry> entries_{};

    void cleanup_owned_temps(std::size_t &cleaned_count,
                             std::size_t &failure_count) noexcept;
    void cleanup_owned_temps_noexcept() noexcept;
    [[nodiscard]] TransactionReport build_report(
        std::optional<std::size_t> failed_index,
        std::size_t cleaned_temp_count,
        std::size_t cleanup_failure_count) const;

  public:
    FileTransaction() noexcept = default;
    ~FileTransaction();

    FileTransaction(const FileTransaction &) = delete;
    FileTransaction &operator=(const FileTransaction &) = delete;
    FileTransaction(FileTransaction &&other) noexcept;
    FileTransaction &operator=(FileTransaction &&other) noexcept;

    [[nodiscard]] TransactionState state() const noexcept { return state_; }
    [[nodiscard]] std::size_t entry_count() const noexcept { return entries_.size(); }

    [[nodiscard]] Result<std::size_t, TransactionError>
    add(const Path &destination, std::span<const std::byte> data);

    [[nodiscard]] Result<std::size_t, TransactionError>
    add(const Path &destination, std::string_view text);

    [[nodiscard]] Result<TransactionReport, TransactionError> prepare();
    [[nodiscard]] Result<TransactionReport, TransactionError> cancel();
    [[nodiscard]] Result<TransactionReport, TransactionError> commit();
};

} // namespace cx::fs
