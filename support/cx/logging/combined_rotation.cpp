// SPDX-License-Identifier: Apache-2.0
#include "combined_rotation.hpp"

#include <algorithm>
#include <limits>
#include <string>
#include <system_error>
#include <utility>

namespace cx::logging {
namespace {

Error filesystem_error(const char* operation, const std::error_code& ec) {
    return {ErrorCode::io, std::string(operation) + ": " + ec.message()};
}

} // namespace

CombinedRotationSink::CombinedRotationSink(std::filesystem::path path, Format format,
                                         CombinedRotation rotation, ClockSource clock)
    : path_(std::move(path)), format_(format), rotation_(rotation),
      clock_(clock ? std::move(clock) : ClockSource{std::chrono::steady_clock::now}) {}

Result<std::shared_ptr<CombinedRotationSink>> CombinedRotationSink::open(
    std::filesystem::path path, CombinedRotation rotation, Format format,
    ClockSource clock_source) {
    if (path.empty() || rotation.max_age.count() < 0 || rotation.retained == 0 ||
        (rotation.max_bytes == 0 && rotation.max_age.count() == 0)) {
        return std::unexpected(Error{ErrorCode::invalid_event, "invalid combined rotation configuration"});
    }
    auto sink = std::shared_ptr<CombinedRotationSink>(new CombinedRotationSink(
        std::move(path), format, rotation, std::move(clock_source)));
    auto opened = sink->open_file();
    if (!opened) return std::unexpected(opened.error());
    return sink;
}

Result<void> CombinedRotationSink::open_file() {
    auto opened = FileSink::open(path_, format_);
    if (!opened) return std::unexpected(opened.error());
    std::error_code ec;
    const auto size = std::filesystem::file_size(path_, ec);
    if (ec) return std::unexpected(filesystem_error("reading active file size", ec));
    file_ = std::move(opened.value());
    size_ = size;
    started_ = clock_();
    return {};
}

Result<void> CombinedRotationSink::prune() {
    while (archives_.size() > rotation_.retained) {
        std::error_code ec;
        std::filesystem::remove(archives_.front(), ec);
        if (ec) return std::unexpected(filesystem_error("removing owned archive", ec));
        archives_.erase(archives_.begin());
    }
    return {};
}

Result<void> CombinedRotationSink::rotate() {
    std::filesystem::path archive;
    for (;;) {
        if (next_archive_ == 0)
            return std::unexpected(Error{ErrorCode::limit, "combined archive names exhausted"});
        archive = path_;
        archive += ".combined." + std::to_string(next_archive_);
        if (next_archive_ == std::numeric_limits<std::uint64_t>::max())
            next_archive_ = 0;
        else
            ++next_archive_;
        std::error_code ec;
        const auto status = std::filesystem::symlink_status(archive, ec);
        if (ec && ec != std::errc::no_such_file_or_directory)
            return std::unexpected(filesystem_error("checking archive name", ec));
        if (status.type() == std::filesystem::file_type::not_found ||
            ec == std::errc::no_such_file_or_directory) break;
    }
    // Allocate ownership storage before changing files.
    archives_.reserve(archives_.size() + 1);
    auto flushed = file_->flush();
    if (!flushed) return std::unexpected(flushed.error());
    file_.reset();
    std::error_code ec;
    std::filesystem::rename(path_, archive, ec);
    if (ec) {
        const auto error = filesystem_error("renaming active file", ec);
        // Restore append access when the rename fails. If reopening also fails,
        // leave the sink closed so a subsequent reopen can retry.
        if (!open_file()) closed_ = true;
        return std::unexpected(error);
    }
    archives_.push_back(std::move(archive));
    auto opened = open_file();
    if (!opened) {
        closed_ = true;
        return std::unexpected(opened.error());
    }
    return prune();
}

Result<void> CombinedRotationSink::write(const Event& event) {
    std::lock_guard lock(mutex_);
    if (closed_ || !file_) return std::unexpected(Error{ErrorCode::closed, "combined rotation sink is closed"});
    auto pruned = prune();
    if (!pruned) return std::unexpected(pruned.error());
    const bool size_due = rotation_.max_bytes != 0 && size_ >= rotation_.max_bytes;
    const bool age_due = rotation_.max_age.count() > 0 &&
        clock_() - started_ >= rotation_.max_age;
    if (size_ != 0 && (size_due || age_due)) {
        auto rotated = rotate();
        if (!rotated) return std::unexpected(rotated.error());
    } else if (size_ == 0 && age_due) {
        started_ = clock_();
    }
    auto written = file_->write(event);
    if (!written) return std::unexpected(written.error());
    // Refresh the physical byte count after formatting and buffering.
    auto flushed = file_->flush();
    if (!flushed) {
        closed_ = true;
        file_.reset();
        return std::unexpected(flushed.error());
    }
    std::error_code ec;
    const auto size = std::filesystem::file_size(path_, ec);
    if (ec) {
        closed_ = true;
        file_.reset();
        return std::unexpected(filesystem_error("reading active file size", ec));
    }
    size_ = size;
    return {};
}

Result<void> CombinedRotationSink::flush() {
    std::lock_guard lock(mutex_);
    if (closed_ || !file_) return std::unexpected(Error{ErrorCode::closed, "combined rotation sink is closed"});
    return file_->flush();
}

Result<void> CombinedRotationSink::close() {
    std::lock_guard lock(mutex_);
    if (closed_) return {};
    if (file_) {
        auto flushed = file_->flush();
        if (!flushed) return std::unexpected(flushed.error());
    }
    file_.reset();
    closed_ = true;
    return {};
}

Result<void> CombinedRotationSink::reopen() {
    std::lock_guard lock(mutex_);
    if (!closed_ && file_) return {};
    auto opened = open_file();
    if (!opened) return std::unexpected(opened.error());
    closed_ = false;
    return prune();
}

} // namespace cx::logging
