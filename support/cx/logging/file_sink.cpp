// SPDX-License-Identifier: Apache-2.0
#include "file_sink.hpp"

#include <limits>
#include <new>
#include <string>
#include <utility>

namespace cx::logging {
namespace {
std::unexpected<Error> io_error(const char* message) {
    return std::unexpected(Error{ErrorCode::io, message});
}

// Refuse non-regular entries, including symlinks. Paths must be exclusively
// controlled by the caller while the sink is in use.
Result<bool> regular_or_missing(const std::filesystem::path& path) {
    std::error_code ec;
    auto status = std::filesystem::symlink_status(path, ec);
    if (ec == std::errc::no_such_file_or_directory) return false;
    if (ec) return io_error("Cannot inspect log path");
    if (!std::filesystem::exists(status)) return false;
    if (!std::filesystem::is_regular_file(status))
        return io_error("Log path is not a regular file");
    return true;
}
}

FileSink::FileSink(std::filesystem::path path, Format format, FileRotation rotation,
                   ClockSource clock_source)
    : path_(std::move(path)), format_(format), rotation_(rotation),
      clock_(clock_source ? std::move(clock_source) : ClockSource{[] {
          return std::chrono::steady_clock::now();
      }}) {}

std::filesystem::path FileSink::archive(std::size_t generation) const {
    auto result = path_;
    result += "." + std::to_string(generation);
    return result;
}

Result<void> FileSink::open_append() {
    auto exists = regular_or_missing(path_);
    if (!exists) return std::unexpected(exists.error());
    stream_.clear();
    stream_.open(path_, std::ios::binary | std::ios::app);
    if (!stream_) return io_error("Cannot open log file for append");
    std::error_code ec;
    size_ = std::filesystem::file_size(path_, ec);
    if (ec) {
        stream_.close();
        return io_error("Cannot determine log file size");
    }
    if (!generation_clock_started_) {
        generation_started_ = clock_();
        generation_clock_started_ = true;
    }
    return {};
}

Result<std::shared_ptr<FileSink>> FileSink::open(
    std::filesystem::path path, Format format, FileRotation rotation,
    ClockSource clock_source) {
    if (path.empty() || path.filename().empty() ||
        (format != Format::text && format != Format::json_lines) ||
        ((rotation.max_bytes == 0 && rotation.max_age.count() == 0) !=
         (rotation.retained == 0)) ||
        rotation.max_age.count() < 0 ||
        rotation.retained == std::numeric_limits<std::size_t>::max())
        return std::unexpected(Error{ErrorCode::invalid_event, "Invalid file sink options"});
    try {
        auto sink = std::shared_ptr<FileSink>(
            new FileSink(std::move(path), format, rotation, std::move(clock_source)));
        auto opened = sink->open_append();
        if (!opened) return std::unexpected(opened.error());
        return sink;
    } catch (const std::bad_alloc&) {
        return std::unexpected(Error{ErrorCode::allocation, "Cannot allocate file sink"});
    }
}

Result<void> FileSink::rotate() {
    // Inspect only explicitly owned names before changing any files.
    for (std::size_t i = 1; i <= rotation_.retained; ++i) {
        auto entry = regular_or_missing(archive(i));
        if (!entry) return std::unexpected(entry.error());
    }
    stream_.flush();
    if (!stream_) {
        stream_.close();
        stream_.clear();
        return io_error("Cannot flush log before rotation");
    }
    stream_.close();
    if (!stream_) {
        stream_.clear();
        return io_error("Cannot close log before rotation");
    }

    // On failure leave completed renames intact. The next write reopens the
    // active path and obtains its current size before attempting rotation.
    std::error_code ec;
    auto oldest = archive(rotation_.retained);
    auto present = regular_or_missing(oldest);
    if (!present) return std::unexpected(present.error());
    if (*present) {
        std::filesystem::remove(oldest, ec);
        if (ec) return io_error("Cannot remove oldest log archive");
    }
    for (std::size_t i = rotation_.retained; i > 1; --i) {
        auto from = archive(i - 1);
        auto exists = regular_or_missing(from);
        if (!exists) return std::unexpected(exists.error());
        if (*exists) {
            std::filesystem::rename(from, archive(i), ec);
            if (ec) return io_error("Cannot advance log archive");
        }
    }
    std::filesystem::rename(path_, archive(1), ec);
    if (ec) return io_error("Cannot archive active log");
    auto opened = open_append();
    if (!opened) return opened;
    generation_started_ = clock_();
    return {};
}

Result<void> FileSink::write(const Event& event) {
    auto record = format_event(event, format_);
    if (!record) return std::unexpected(record.error());
    try {
        // format_event owns the single record delimiter for both formats.
        if (record->size() > static_cast<std::uintmax_t>(
                std::numeric_limits<std::streamsize>::max()))
            return std::unexpected(Error{ErrorCode::limit, "Log record is too large"});
        std::lock_guard lock(mutex_);
        if (!stream_.is_open()) {
            auto opened = open_append();
            if (!opened) return opened;
        }
        const auto bytes = static_cast<std::uintmax_t>(record->size());
        const bool age_reached = rotation_.max_age.count() > 0 && size_ != 0 &&
            clock_() - generation_started_ >= rotation_.max_age;
        const bool size_reached = rotation_.max_bytes && size_ &&
            (size_ >= rotation_.max_bytes || bytes > rotation_.max_bytes - size_);
        if (age_reached || size_reached) {
            auto rotated = rotate();
            if (!rotated) return rotated;
        }
        stream_.write(record->data(), static_cast<std::streamsize>(bytes));
        stream_.flush();
        if (!stream_) {
            // A failed write may have accepted a prefix. Never replay it.
            stream_.close();
            stream_.clear();
            return io_error("Cannot write or flush log record");
        }
        if (bytes > std::numeric_limits<std::uintmax_t>::max() - size_) {
            stream_.close();
            stream_.clear();
        } else {
            size_ += bytes;
        }
        return {};
    } catch (const std::bad_alloc&) {
        return std::unexpected(Error{ErrorCode::allocation, "Cannot allocate log record"});
    }
}

Result<void> FileSink::flush() {
    std::lock_guard lock(mutex_);
    if (!stream_.is_open()) {
        auto opened = open_append();
        if (!opened) return opened;
    }
    stream_.flush();
    if (!stream_) {
        stream_.close();
        stream_.clear();
        return io_error("Cannot flush log file");
    }
    return {};
}

} // namespace cx::logging
