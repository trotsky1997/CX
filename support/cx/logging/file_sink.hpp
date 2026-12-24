#pragma once
// SPDX-License-Identifier: Apache-2.0
#include "logger.hpp"
#include "format.hpp"

#include <chrono>
#include <cstdint>
#include <filesystem>
#include <fstream>
#include <functional>
#include <memory>
#include <mutex>

namespace cx::logging {

// Rotation is disabled when both max_bytes and max_age are zero. When enabled,
// retained specifies the number of sibling archives, excluding the active file.
// The caller grants ownership of path.1 through path.retained for rotation.
struct FileRotation {
    std::uint64_t max_bytes = 0;
    std::size_t retained = 0;
    std::chrono::seconds max_age{0};
};

class FileSink final : public Sink {
public:
    using ClockSource = std::function<std::chrono::steady_clock::time_point()>;

private:
    const std::filesystem::path path_;
    const Format format_;
    const FileRotation rotation_;
    const ClockSource clock_;
    std::mutex mutex_;
    std::ofstream stream_;
    std::uintmax_t size_ = 0;
    std::chrono::steady_clock::time_point generation_started_{};
    bool generation_clock_started_ = false;

    FileSink(std::filesystem::path, Format, FileRotation, ClockSource);
    Result<void> open_append();
    Result<void> rotate();
    std::filesystem::path archive(std::size_t) const;

public:
    FileSink(const FileSink&) = delete;
    FileSink& operator=(const FileSink&) = delete;
    ~FileSink() override = default;

    // Opens or creates the caller-selected file in binary append mode.
    // An oversized record is written intact to an empty active file.
    // clock_source defaults to steady_clock::now and is injectable for tests.
    static Result<std::shared_ptr<FileSink>> open(
        std::filesystem::path path, Format format = Format::text,
        FileRotation rotation = {}, ClockSource clock_source = {});

    Result<void> write(const Event&) override;
    Result<void> flush() override;
};

} // namespace cx::logging
