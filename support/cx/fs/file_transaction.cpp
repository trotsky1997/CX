// SPDX-License-Identifier: Apache-2.0
#include <cx/fs/file_transaction.hpp>

#include <atomic>
#include <cerrno>
#include <cstddef>
#include <expected>
#include <filesystem>
#include <fstream>
#include <limits>
#include <system_error>
#include <utility>
#include <version>

namespace cx::fs {

namespace {

[[nodiscard]] bool same_destination(const Path &lhs, const Path &rhs) {
    if (lhs.native() == rhs.native()) {
        return true;
    }
    return lhs.native().lexically_normal() == rhs.native().lexically_normal();
}

// Creates an exclusive staging file at staging_path, writes payload, flushes,
// and closes. Sets created_file=true only if opening/creating the new file
// succeeded so callers never take cleanup ownership of a pre-existing file.
[[nodiscard]] bool write_exclusive_staging_file(const Path &staging_path,
                                                std::span<const std::byte> payload,
                                                TransactionOperation &failed_op,
                                                int &out_errno,
                                                bool &created_file) {
    created_file = false;
    out_errno = 0;

    std::ios_base::openmode mode = std::ios::binary | std::ios::out;
#ifdef __cpp_lib_ios_noreplace
    mode |= std::ios::noreplace;
#else
    std::error_code ec;
    if (std::filesystem::exists(staging_path.native(), ec)) {
        failed_op = TransactionOperation::temp_open;
        out_errno = EEXIST;
        return false;
    }
    if (ec) {
        failed_op = TransactionOperation::temp_open;
        out_errno = ec.value();
        return false;
    }
    mode |= std::ios::trunc;
#endif

    errno = 0;
    std::ofstream stream(staging_path.native(), mode);
    if (!stream.is_open()) {
        failed_op = TransactionOperation::temp_open;
        out_errno = errno;
        return false;
    }
    created_file = true;

    std::size_t offset = 0;
    const auto max_chunk =
        static_cast<std::size_t>(std::numeric_limits<std::streamsize>::max());
    while (offset < payload.size()) {
        const std::size_t remaining = payload.size() - offset;
        const std::size_t chunk = remaining < max_chunk ? remaining : max_chunk;
        errno = 0;
        stream.write(reinterpret_cast<const char *>(payload.data() + offset),
                     static_cast<std::streamsize>(chunk));
        if (!stream) {
            failed_op = TransactionOperation::temp_write;
            out_errno = errno;
            stream.close();
            return false;
        }
        offset += chunk;
    }

    errno = 0;
    stream.flush();
    if (!stream) {
        failed_op = TransactionOperation::temp_flush;
        out_errno = errno;
        stream.close();
        return false;
    }

    errno = 0;
    stream.close();
    if (!stream) {
        failed_op = TransactionOperation::temp_close;
        out_errno = errno;
        return false;
    }

    return true;
}

} // namespace

FileTransaction::~FileTransaction() {
    cleanup_owned_temps_noexcept();
}

FileTransaction::FileTransaction(FileTransaction &&other) noexcept
    : state_(other.state_), entries_(std::move(other.entries_)) {
    other.entries_.clear();
    other.state_ = TransactionState::cancelled;
}

FileTransaction &FileTransaction::operator=(FileTransaction &&other) noexcept {
    if (this == &other) {
        return *this;
    }
    cleanup_owned_temps_noexcept();
    state_ = other.state_;
    entries_ = std::move(other.entries_);
    other.entries_.clear();
    other.state_ = TransactionState::cancelled;
    return *this;
}

void FileTransaction::cleanup_owned_temps(std::size_t &cleaned_count,
                                          std::size_t &failure_count) noexcept {
    for (auto &entry : entries_) {
        if (!entry.temp_owned || !entry.staging_path.has_value()) {
            continue;
        }
        auto removed = detail::atomic_remove_temporary_native(*entry.staging_path);
        if (removed) {
            entry.temp_owned = false;
            entry.temp_cleaned = true;
            ++cleaned_count;
        } else {
            entry.cleanup_error = removed.error();
            ++failure_count;
        }
    }
}

void FileTransaction::cleanup_owned_temps_noexcept() noexcept {
    std::size_t cleaned = 0;
    std::size_t failures = 0;
    cleanup_owned_temps(cleaned, failures);
}

TransactionReport FileTransaction::build_report(std::optional<std::size_t> failed_index,
                                                std::size_t cleaned_temp_count,
                                                std::size_t cleanup_failure_count) const {
    TransactionReport report{};
    report.state = state_;
    report.total_entries = entries_.size();
    report.cleaned_temp_count = cleaned_temp_count;
    report.cleanup_failure_count = cleanup_failure_count;
    report.failed_index = failed_index;
    report.entries.reserve(entries_.size());

    for (std::size_t i = 0; i < entries_.size(); ++i) {
        const auto &entry = entries_[i];
        if (entry.status == TransactionEntryStatus::prepared) {
            ++report.prepared_count;
        } else if (entry.status == TransactionEntryStatus::committed) {
            ++report.committed_count;
        }
        report.entries.push_back(TransactionEntryReport{
            .index = i,
            .destination = entry.destination,
            .staging_path = entry.staging_path,
            .status = entry.status,
            .staged_bytes = entry.staged_bytes,
            .path_error = entry.path_error,
            .native_error = entry.native_error,
            .io_errno = entry.io_errno,
            .cleanup_error = entry.cleanup_error,
            .temp_cleaned = entry.temp_cleaned,
        });
    }
    report.uncommitted_count = report.total_entries - report.committed_count;
    return report;
}

Result<std::size_t, TransactionError>
FileTransaction::add(const Path &destination, std::span<const std::byte> data) {
    if (state_ != TransactionState::building) {
        return std::unexpected(TransactionError{
            .operation = TransactionOperation::invalid_state,
            .report = build_report(std::nullopt, 0, 0),
        });
    }
    if (!detail::valid_atomic_target_form(destination)) {
        return std::unexpected(TransactionError{
            .operation = TransactionOperation::invalid_destination,
            .report = build_report(std::nullopt, 0, 0),
        });
    }
    for (const auto &existing : entries_) {
        if (same_destination(existing.destination, destination)) {
            return std::unexpected(TransactionError{
                .operation = TransactionOperation::duplicate_destination,
                .report = build_report(std::nullopt, 0, 0),
            });
        }
    }

    Entry entry{.destination = destination};
    entry.payload.assign(data.begin(), data.end());
    entries_.push_back(std::move(entry));
    return entries_.size() - 1;
}

Result<std::size_t, TransactionError>
FileTransaction::add(const Path &destination, std::string_view text) {
    return add(destination, std::as_bytes(std::span<const char>{text.data(), text.size()}));
}

Result<TransactionReport, TransactionError> FileTransaction::prepare() {
    if (state_ != TransactionState::building) {
        return std::unexpected(TransactionError{
            .operation = TransactionOperation::invalid_state,
            .report = build_report(std::nullopt, 0, 0),
        });
    }

    const std::uint64_t pid = detail::atomic_process_id();
    for (std::size_t i = 0; i < entries_.size(); ++i) {
        auto &entry = entries_[i];
        const std::uint64_t seq =
            detail::atomic_sequence().fetch_add(1, std::memory_order_relaxed);
        auto temp_path = detail::atomic_temporary_path(entry.destination, pid, seq);
        if (!temp_path) {
            entry.status = TransactionEntryStatus::stage_failed;
            entry.path_error = temp_path.error();
            for (std::size_t j = i + 1; j < entries_.size(); ++j) {
                entries_[j].status = TransactionEntryStatus::aborted;
            }
            for (auto &e : entries_) {
                std::vector<std::byte>{}.swap(e.payload);
            }
            std::size_t cleaned = 0;
            std::size_t failures = 0;
            cleanup_owned_temps(cleaned, failures);
            state_ = TransactionState::failed;
            return std::unexpected(TransactionError{
                .operation = TransactionOperation::temp_path,
                .entry_index = i,
                .path_error = entry.path_error,
                .report = build_report(i, cleaned, failures),
            });
        }

        entry.staging_path = std::move(*temp_path);

        TransactionOperation io_op = TransactionOperation::temp_open;
        int io_err = 0;
        bool created_file = false;
        const bool ok = write_exclusive_staging_file(
            *entry.staging_path, entry.payload, io_op, io_err, created_file);
        if (created_file) {
            entry.temp_owned = true;
        }
        if (!ok) {
            entry.status = TransactionEntryStatus::stage_failed;
            if (io_err != 0) {
                entry.io_errno = io_err;
            }
            for (std::size_t j = i + 1; j < entries_.size(); ++j) {
                entries_[j].status = TransactionEntryStatus::aborted;
            }
            for (auto &e : entries_) {
                std::vector<std::byte>{}.swap(e.payload);
            }
            std::size_t cleaned = 0;
            std::size_t failures = 0;
            cleanup_owned_temps(cleaned, failures);
            state_ = TransactionState::failed;
            return std::unexpected(TransactionError{
                .operation = io_op,
                .entry_index = i,
                .io_errno = entry.io_errno,
                .report = build_report(i, cleaned, failures),
            });
        }

        entry.status = TransactionEntryStatus::prepared;
        entry.staged_bytes = entry.payload.size();
        std::vector<std::byte>{}.swap(entry.payload);
    }

    state_ = TransactionState::prepared;
    return build_report(std::nullopt, 0, 0);
}

Result<TransactionReport, TransactionError> FileTransaction::cancel() {
    if (state_ != TransactionState::building && state_ != TransactionState::prepared) {
        return std::unexpected(TransactionError{
            .operation = TransactionOperation::invalid_state,
            .report = build_report(std::nullopt, 0, 0),
        });
    }

    for (auto &entry : entries_) {
        std::vector<std::byte>{}.swap(entry.payload);
    }

    std::size_t cleaned = 0;
    std::size_t failures = 0;
    cleanup_owned_temps(cleaned, failures);

    for (auto &entry : entries_) {
        entry.status = TransactionEntryStatus::cancelled;
    }
    state_ = TransactionState::cancelled;

    TransactionReport report = build_report(std::nullopt, cleaned, failures);
    if (failures > 0) {
        std::optional<std::size_t> first_fail;
        std::optional<detail::AtomicNativeError> first_err;
        for (const auto &e : report.entries) {
            if (e.cleanup_error.has_value()) {
                first_fail = e.index;
                first_err = e.cleanup_error;
                break;
            }
        }
        return std::unexpected(TransactionError{
            .operation = TransactionOperation::cleanup,
            .entry_index = first_fail,
            .native_error = first_err,
            .report = std::move(report),
        });
    }

    return report;
}

Result<TransactionReport, TransactionError> FileTransaction::commit() {
    if (state_ != TransactionState::prepared) {
        return std::unexpected(TransactionError{
            .operation = TransactionOperation::invalid_state,
            .report = build_report(std::nullopt, 0, 0),
        });
    }

    for (std::size_t i = 0; i < entries_.size(); ++i) {
        auto &entry = entries_[i];
        auto replaced =
            detail::atomic_replace_native(*entry.staging_path, entry.destination);
        if (replaced) {
            // The staged temporary file was moved onto destination by the OS.
            entry.temp_owned = false;
            entry.status = TransactionEntryStatus::committed;
            continue;
        }

        entry.status = TransactionEntryStatus::commit_failed;
        entry.native_error = replaced.error();
        for (std::size_t j = i + 1; j < entries_.size(); ++j) {
            entries_[j].status = TransactionEntryStatus::aborted;
        }

        std::size_t cleaned = 0;
        std::size_t failures = 0;
        cleanup_owned_temps(cleaned, failures);
        state_ = TransactionState::failed;

        return std::unexpected(TransactionError{
            .operation = TransactionOperation::commit,
            .entry_index = i,
            .native_error = entry.native_error,
            .report = build_report(i, cleaned, failures),
        });
    }

    state_ = TransactionState::committed;
    return build_report(std::nullopt, 0, 0);
}

} // namespace cx::fs
