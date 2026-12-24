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

// At least one limit must be positive. Retention excludes the active file.
struct CombinedRotation {
    std::uint64_t max_bytes = 0;
    std::chrono::seconds max_age{0};
    std::size_t retained = 0;
};

// Archives are named path.combined.N. Existing entries are skipped and are
// never adopted for retention. The caller must exclusively control the active
// path and archive names while this sink is in use.
class CombinedRotationSink final : public Sink {
public:
    using ClockSource = FileSink::ClockSource;

private:
    const std::filesystem::path path_;
    const Format format_;
    const CombinedRotation rotation_;
    const ClockSource clock_;
    std::mutex mutex_;
    std::shared_ptr<FileSink> file_;
    std::chrono::steady_clock::time_point started_{};
    std::uintmax_t size_ = 0;
    std::vector<std::filesystem::path> archives_;
    std::uint64_t next_archive_ = 1;
    bool closed_ = false;

    CombinedRotationSink(std::filesystem::path, Format, CombinedRotation, ClockSource);
    Result<void> open_file();
    Result<void> rotate();
    Result<void> prune();

public:
    CombinedRotationSink(const CombinedRotationSink&) = delete;
    CombinedRotationSink& operator=(const CombinedRotationSink&) = delete;
    ~CombinedRotationSink() override = default;

    // Opens for append. The elapsed interval starts on open, including when
    // the active file already exists. A zero limit disables that trigger.
    static Result<std::shared_ptr<CombinedRotationSink>> open(
        std::filesystem::path path, CombinedRotation rotation,
        Format format = Format::text, ClockSource clock_source = {});

    // Rotation occurs before a write when the active file has reached its
    // byte limit or its elapsed interval. Records remain intact.
    Result<void> write(const Event&) override;
    Result<void> flush() override;

    // Reopen starts a new interval and preserves this instance's archives.
    Result<void> close();
    Result<void> reopen();
};

} // namespace cx::logging
