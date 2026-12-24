// SPDX-License-Identifier: Apache-2.0
#include "time_rotation.hpp"

#include <limits>
#include <new>
#include <string>
#include <utility>

namespace cx::logging {
namespace {
std::unexpected<Error> rotation_error(ErrorCode code, const char* message) {
    return std::unexpected(Error{code, message});
}

Result<bool> entry_exists(const std::filesystem::path& path) {
    std::error_code ec;
    const auto status = std::filesystem::symlink_status(path, ec);
    if (ec == std::errc::no_such_file_or_directory) return false;
    if (ec) return rotation_error(ErrorCode::io, "Cannot inspect archive path");
    return std::filesystem::exists(status);
}
}

TimeRotationSink::TimeRotationSink(std::filesystem::path path, Format format,
                                   std::chrono::seconds max_age,
                                   std::size_t retained, ClockSource clock_source)
    : path_(std::move(path)), format_(format), max_age_(max_age), retained_(retained),
      clock_(clock_source ? std::move(clock_source) : ClockSource{[] {
          return std::chrono::steady_clock::now();
      }}) {}

Result<void> TimeRotationSink::open_file() {
    // FileSink handles formatting, append mode, and active path validation.
    auto opened = FileSink::open(path_, format_);
    if (!opened) return std::unexpected(opened.error());
    file_ = std::move(*opened);
    return {};
}

Result<std::shared_ptr<TimeRotationSink>> TimeRotationSink::open(
    std::filesystem::path path, std::chrono::seconds max_age,
    std::size_t retained, Format format, ClockSource clock_source) {
    if (path.empty() || path.filename().empty() || max_age.count() <= 0 ||
        retained == 0 || (format != Format::text && format != Format::json_lines))
        return rotation_error(ErrorCode::invalid_event, "Invalid time rotation options");
    try {
        auto sink = std::shared_ptr<TimeRotationSink>(new TimeRotationSink(
            std::move(path), format, max_age, retained, std::move(clock_source)));
        auto opened = sink->open_file();
        if (!opened) return std::unexpected(opened.error());
        sink->started_ = sink->clock_();
        return sink;
    } catch (const std::bad_alloc&) {
        return rotation_error(ErrorCode::allocation, "Cannot allocate time rotation sink");
    }
}

Result<void> TimeRotationSink::rotate() {
    // Select an unused name. symlink_status also detects dangling symlinks.
    std::filesystem::path destination;
    for (;;) {
        if (next_archive_ == std::numeric_limits<std::uint64_t>::max())
            return rotation_error(ErrorCode::limit, "Archive sequence exhausted");
        destination = path_;
        destination += ".time." + std::to_string(next_archive_++);
        auto exists = entry_exists(destination);
        if (!exists) return std::unexpected(exists.error());
        if (!*exists) break;
    }

    // Reserve bookkeeping before changing the filesystem.
    archives_.push_back(destination);
    if (file_) {
        auto flushed = file_->flush();
        if (!flushed) {
            archives_.pop_back();
            return flushed;
        }
        file_.reset();
    }
    std::error_code ec;
    std::filesystem::rename(path_, destination, ec);
    if (ec) {
        archives_.pop_back();
        // A later write can reopen the active path if this attempt fails.
        auto reopened = open_file();
        if (!reopened) return reopened;
        return rotation_error(ErrorCode::io, "Cannot archive active log");
    }

    started_ = clock_();
    return {};
}

Result<void> TimeRotationSink::write(const Event& event) {
    std::lock_guard lock(mutex_);
    if (closed_) return rotation_error(ErrorCode::closed, "Time rotation sink is closed");
    try {
        // Retry retention after a previous filesystem failure. Only paths
        // successfully renamed by this instance enter archives_.
        auto prune = [this]() -> Result<void> {
            while (archives_.size() > retained_) {
                std::error_code ec;
                std::filesystem::remove(archives_.front(), ec);
                if (ec) return rotation_error(ErrorCode::io, "Cannot remove owned archive");
                archives_.erase(archives_.begin());
            }
            return {};
        };
        auto pruned = prune();
        if (!pruned) return pruned;
        if (!file_) {
            auto opened = open_file();
            if (!opened) return opened;
        }
        if (clock_() - started_ >= max_age_) {
            std::error_code ec;
            const auto size = std::filesystem::file_size(path_, ec);
            if (ec) return rotation_error(ErrorCode::io, "Cannot determine active log size");
            if (size != 0) {
                auto rotated = rotate();
                if (!rotated) return rotated;
                pruned = prune();
                if (!pruned) return pruned;
                auto opened = open_file();
                if (!opened) return opened;
            } else {
                // An empty generation needs no archive.
                started_ = clock_();
            }
        }
        return file_->write(event);
    } catch (const std::bad_alloc&) {
        return rotation_error(ErrorCode::allocation, "Cannot allocate rotation data");
    }
}

Result<void> TimeRotationSink::flush() {
    std::lock_guard lock(mutex_);
    if (closed_) return rotation_error(ErrorCode::closed, "Time rotation sink is closed");
    try {
        if (!file_) {
            auto opened = open_file();
            if (!opened) return opened;
        }
        return file_->flush();
    } catch (const std::bad_alloc&) {
        return rotation_error(ErrorCode::allocation, "Cannot allocate log data");
    }
}

Result<void> TimeRotationSink::close() {
    std::lock_guard lock(mutex_);
    if (closed_) return {};
    closed_ = true;
    if (!file_) return {};
    auto result = file_->flush();
    file_.reset();
    return result;
}

Result<void> TimeRotationSink::reopen() {
    std::lock_guard lock(mutex_);
    if (!closed_) return {};
    try {
        auto opened = open_file();
        if (!opened) return opened;
        started_ = clock_();
        closed_ = false;
        return {};
    } catch (const std::bad_alloc&) {
        return rotation_error(ErrorCode::allocation, "Cannot allocate log data");
    }
}

} // namespace cx::logging
