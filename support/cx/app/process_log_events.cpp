// SPDX-License-Identifier: Apache-2.0
#include <cx/app/process_log_events.hpp>

#include <algorithm>
#include <array>
#include <type_traits>
#include <utility>

namespace cx::app {
namespace {

// Preserve complete Unicode scalars and replace malformed bytes with ASCII
// question marks. A partial scalar at a truncation boundary is discarded.
std::string clean_utf8(std::string_view input, bool truncated) {
    std::string out;
    out.reserve(input.size());
    for (std::size_t i = 0; i < input.size();) {
        const auto lead = static_cast<unsigned char>(input[i]);
        const std::size_t width = lead < 0x80 ? 1 :
            lead >= 0xc2 && lead <= 0xdf ? 2 :
            lead >= 0xe0 && lead <= 0xef ? 3 :
            lead >= 0xf0 && lead <= 0xf4 ? 4 : 0;
        if (width == 1) {
            out.push_back(input[i++]);
            continue;
        }
        bool valid = width != 0;
        const auto remaining = input.size() - i;
        const auto available = std::min(width, remaining);
        for (std::size_t j = 1; valid && j < available; ++j) {
            const auto c = static_cast<unsigned char>(input[i + j]);
            valid = (c & 0xc0) == 0x80;
            if (j == 1) {
                valid = valid && !(lead == 0xe0 && c < 0xa0) &&
                    !(lead == 0xed && c >= 0xa0) &&
                    !(lead == 0xf0 && c < 0x90) &&
                    !(lead == 0xf4 && c >= 0x90);
            }
        }
        if (valid && remaining < width && truncated) break;
        if (valid && remaining >= width) {
            out.append(input.substr(i, width));
            i += width;
        } else {
            out.push_back('?');
            ++i;
        }
    }
    return out;
}

// Buffer interfaces can expose a byte view or contiguous data directly.
template<class B>
std::span<const std::byte> buffer_bytes(const B& buffer) {
    if constexpr (requires { buffer.bytes(); }) {
        const auto& bytes = buffer.bytes();
        return std::as_bytes(std::span(bytes.data(), bytes.size()));
    } else if constexpr (requires { buffer.view(); }) {
        const auto& bytes = buffer.view();
        return std::as_bytes(std::span(bytes.data(), bytes.size()));
    } else {
        return std::as_bytes(std::span(buffer.data(), buffer.size()));
    }
}

} // namespace

ProcessLogEvents::ProcessLogEvents(logging::Logger& logger, std::string operation,
                                   ProcessLogOptions options)
    : logger_(logger), operation_(std::move(operation)), options_(std::move(options)) {}

ProcessLogEvents::StreamState& ProcessLogEvents::state(ProcessLogStream stream) noexcept {
    return stream == ProcessLogStream::stdout_stream ? stdout_ : stderr_;
}

void ProcessLogEvents::append(StreamState& s, char c) {
    if (s.line.size() < options_.max_line_bytes) s.line.push_back(c);
    else s.truncated = true;
}

void ProcessLogEvents::emit(ProcessLogStream stream, StreamState& s) {
    const bool is_stdout = stream == ProcessLogStream::stdout_stream;
    const auto level = is_stdout ? options_.stdout_level : options_.stderr_level;
    try {
        if (!logger_.enabled(level)) {
            ++stats_.filtered;
        } else {
            auto message = clean_utf8(s.line, s.truncated);
            if (options_.redact) message = options_.redact(message, s.truncated);
            const std::array<logging::Field, 3> fields{{
                {"operation", operation_},
                {"stream", std::string(is_stdout ? "stdout" : "stderr")},
                {"truncated", std::string(s.truncated ? "true" : "false")}
            }};
            auto result = logger_.log(level, "process", message, fields);
            if (!result) {
                ++stats_.failed;
            } else if (!result->accepted) {
                ++stats_.filtered;
            } else {
                ++stats_.accepted;
                stats_.sink_failures += result->failures.size();
            }
        }
    } catch (...) {
        // A redactor or sink may throw. Never fall back to unredacted text.
        ++stats_.failed;
    }
    s.line.clear();
    s.truncated = false;
}

bool ProcessLogEvents::feed(ProcessLogStream stream, std::span<const std::byte> bytes) {
    auto& s = state(stream);
    if (s.closed) return false;
    for (auto byte : bytes) {
        const char c = static_cast<char>(std::to_integer<unsigned char>(byte));
        if (c == '\n') {
            s.pending_cr = false;
            emit(stream, s);
        } else {
            if (s.pending_cr) append(s, '\r');
            s.pending_cr = c == '\r';
            if (!s.pending_cr) append(s, c);
        }
    }
    return true;
}

bool ProcessLogEvents::feed(ProcessLogStream stream, std::string_view text) {
    return feed(stream, std::as_bytes(std::span(text.data(), text.size())));
}

void ProcessLogEvents::finish(ProcessLogStream stream, bool source_truncated) {
    auto& s = state(stream);
    if (s.closed) return;
    s.closed = true;
    if (s.pending_cr) {
        append(s, '\r');
        s.pending_cr = false;
    }
    s.truncated = s.truncated || source_truncated;
    if (!s.line.empty() || s.truncated) emit(stream, s);
}

ProcessLogStats log_captured_process(logging::Logger& logger, std::string operation,
                                     const CapturedProcess& capture,
                                     ProcessLogOptions options) {
    ProcessLogEvents events(logger, std::move(operation), std::move(options));
    (void)events.feed(ProcessLogStream::stdout_stream, buffer_bytes(capture.stdout_bytes));
    events.finish(ProcessLogStream::stdout_stream, capture.stdout_truncated);
    (void)events.feed(ProcessLogStream::stderr_stream, buffer_bytes(capture.stderr_bytes));
    events.finish(ProcessLogStream::stderr_stream, capture.stderr_truncated);
    return events.stats();
}

} // namespace cx::app
