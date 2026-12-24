#pragma once
// SPDX-License-Identifier: Apache-2.0
#ifndef CX_APP_BUILDING_MODULE
#include <cx/app/process.hpp>
#include <cx/core/buffer.hpp>
#include <cx/core/result.hpp>

#include <chrono>
#include <cstddef>
#include <cstdint>
#include <optional>
#include <stop_token>
#include <string_view>
#include <system_error>
#include <utility>
#endif

namespace cx::app {

struct CaptureOptions {
    std::size_t max_stdout_bytes = std::size_t{1024} * 1024;
    std::size_t max_stderr_bytes = std::size_t{1024} * 1024;
    std::optional<std::chrono::steady_clock::time_point> deadline;
    std::stop_token stop_token{};
};

struct CapturedProcess {
    ProcessStatus status;
    Buffer stdout_bytes;
    Buffer stderr_bytes;
    bool stdout_truncated = false;
    bool stderr_truncated = false;
    bool cancelled = false;
};

enum class CaptureStage : std::uint8_t {
    validate,
    pipe,
    spawn,
    capture,
    wait,
    reap,
};

// Fixed-layout error describing process capture failures without retaining
// paths, arguments, environment data, or captured stream bytes.
class CaptureError {
    CaptureStage stage_;
    std::error_code native_error_;

  public:
    CaptureError(CaptureStage stage, std::error_code error = {}) noexcept
        : stage_(stage), native_error_(error) {}

    [[nodiscard]] CaptureStage stage() const noexcept { return stage_; }
    [[nodiscard]] const std::error_code &native_error() const noexcept { return native_error_; }
    bool operator==(const CaptureError &) const noexcept = default;
};

namespace detail {
[[nodiscard]] Result<CapturedProcess, CaptureError>
process_run_capture_native(const ProcessCommand &, CaptureOptions);
}

// Runs synchronously with the specified child environment and separate captured stdout and
// stderr pipes. No shell is used. Nonzero exit codes and POSIX signals return
// normally in CapturedProcess::status; CaptureError reports launch, I/O, or wait
// failures.
[[nodiscard]] inline Result<CapturedProcess, CaptureError>
run_capture(const ProcessCommand &command, CaptureOptions options = {}) {
    if (command.executable.empty() ||
        command.executable.utf8().find('\0') != std::string_view::npos) {
        return std::unexpected(CaptureError(CaptureStage::validate));
    }
    for (const auto &arg : command.argv) {
        if (arg.utf8().find('\0') != std::string_view::npos) {
            return std::unexpected(CaptureError(CaptureStage::validate));
        }
    }
    return detail::process_run_capture_native(command, options);
}

} // namespace cx::app
