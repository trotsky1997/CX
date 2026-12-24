#pragma once
// SPDX-License-Identifier: Apache-2.0

#include <cx/app/capture.hpp>
#include <cx/logging/logger.hpp>

#include <cstddef>
#include <functional>
#include <span>
#include <string>
#include <string_view>

namespace cx::app {

enum class ProcessLogStream { stdout_stream, stderr_stream };

struct ProcessLogOptions {
    std::size_t max_line_bytes = 4096;
    logging::Level stdout_level = logging::Level::info;
    logging::Level stderr_level = logging::Level::error;
    // Receives a bounded, valid UTF-8 line and its truncation status.
    // Return the text permitted for logging. Exceptions suppress the line.
    std::function<std::string(std::string_view, bool)> redact;
};

struct ProcessLogStats {
    std::size_t accepted = 0;
    std::size_t filtered = 0;
    std::size_t failed = 0;
    std::size_t sink_failures = 0;
};

// Borrows the logger, which must outlive the adapter. Calls must be serialized
// by the owner. Each stream has independent framing and completion state.
class ProcessLogEvents {
    struct StreamState {
        std::string line;
        bool pending_cr = false;
        bool truncated = false;
        bool closed = false;
    };

    logging::Logger& logger_;
    std::string operation_;
    ProcessLogOptions options_;
    ProcessLogStats stats_;
    StreamState stdout_;
    StreamState stderr_;

    StreamState& state(ProcessLogStream) noexcept;
    void append(StreamState&, char);
    void emit(ProcessLogStream, StreamState&);

public:
    ProcessLogEvents(logging::Logger&, std::string operation, ProcessLogOptions = {});
    ProcessLogEvents(const ProcessLogEvents&) = delete;
    ProcessLogEvents& operator=(const ProcessLogEvents&) = delete;

    // Returns false if the stream is already closed. Logging failures are
    // recorded in stats and do not interrupt processing of subsequent lines.
    [[nodiscard]] bool feed(ProcessLogStream, std::span<const std::byte>);
    [[nodiscard]] bool feed(ProcessLogStream, std::string_view);

    // Flushes an unterminated final line. Set source_truncated when the
    // capture discarded bytes. Repeated calls have no effect.
    void finish(ProcessLogStream, bool source_truncated = false);
    [[nodiscard]] const ProcessLogStats& stats() const noexcept { return stats_; }
};

// Logs an already-owned capture. stdout is emitted before stderr because a
// CapturedProcess does not retain interleaving information.
[[nodiscard]] ProcessLogStats log_captured_process(
    logging::Logger&, std::string operation, const CapturedProcess&,
    ProcessLogOptions = {});

} // namespace cx::app
