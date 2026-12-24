#pragma once
// SPDX-License-Identifier: Apache-2.0
#include "file_sink.hpp"

#include <chrono>
#include <cstdint>
#include <filesystem>
#include <memory>
#include <mutex>
#include <vector>

namespace cx::logging {

// Archives created by this instance are named path.time.N. Existing entries
// are skipped and are never adopted for retention. The caller must exclusively
// control the active path and the archive names while the sink is in use.
class TimeRotationSink final : public Sink {
public:
    using ClockSource = FileSink::ClockSource;

private:
    const std::filesystem::path path_;
    const Format format_;
    const std::chrono::seconds max_age_;
    const std::size_t retained_;
    const ClockSource clock_;
    std::mutex mutex_;
    std::shared_ptr<FileSink> file_;
    std::chrono::steady_clock::time_point started_{};
    std::vector<std::filesystem::path> archives_;
    std::uint64_t next_archive_ = 1;
    bool closed_ = false;

    TimeRotationSink(std::filesystem::path, Format, std::chrono::seconds,
                     std::size_t, ClockSource);
    Result<void> open_file();
    Result<void> rotate();

public:
    TimeRotationSink(const TimeRotationSink&) = delete;
    TimeRotationSink& operator=(const TimeRotationSink&) = delete;
    ~TimeRotationSink() override = default;

    // Opens the caller-selected path for append. The elapsed interval starts
    // when the sink opens, including when the active file already exists.
    // Both max_age and retained must be positive. retained excludes the active file.
    static Result<std::shared_ptr<TimeRotationSink>> open(
        std::filesystem::path path, std::chrono::seconds max_age,
        std::size_t retained, Format format = Format::text,
        ClockSource clock_source = {});

    Result<void> write(const Event&) override;
    Result<void> flush() override;

    // Closing is idempotent. Writes and flushes return closed until reopened.
    // Reopening starts a new elapsed interval and preserves archive ownership.
    Result<void> close();
    Result<void> reopen();
};

} // namespace cx::logging
