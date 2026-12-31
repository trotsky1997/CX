// SPDX-License-Identifier: Apache-2.0
#include "frame.hpp"

#include <algorithm>
#include <array>
#include <utility>

namespace cx::ipc {
namespace {
constexpr std::size_t read_scratch_bytes = 16u * 1024u;

using Clock = std::chrono::steady_clock;

std::chrono::milliseconds remaining_until(Clock::time_point deadline) {
    const auto now = Clock::now();
    if (now >= deadline) return std::chrono::milliseconds::zero();
    const auto remaining = deadline - now;
    auto result = std::chrono::duration_cast<std::chrono::milliseconds>(remaining);
    if (result < remaining) ++result;
    return result;
}

Error progress_error(Error error, std::size_t sent) {
    error.operation = "MessageStream::send_for";
    error.message += "; frame is incomplete after " + std::to_string(sent) + " bytes were sent";
    return error;
}
} // namespace

Result<void> MessageStream::send_for(const Frame& frame, std::chrono::milliseconds timeout,
                                     std::stop_token stop) {
    if (!connection_.open())
        return std::unexpected(Error{ErrorCode::closed, "MessageStream::send_for", "connection is closed"});

    auto encoded = encode_frame(frame, limits_);
    if (!encoded) return std::unexpected(std::move(encoded.error()));

    const auto deadline = Clock::now() + std::max(timeout, std::chrono::milliseconds::zero());
    const auto bytes = encoded->bytes();
    std::size_t sent = 0;
    while (sent < bytes.size()) {
        auto written = connection_.write_some_for(bytes.subspan(sent), remaining_until(deadline), stop);
        if (!written) {
            auto error = std::move(written.error());
            if (sent != 0) {
                connection_.close();
                return std::unexpected(progress_error(std::move(error), sent));
            }
            error.operation = "MessageStream::send_for";
            return std::unexpected(std::move(error));
        }
        if (*written == 0 || *written > bytes.size() - sent) {
            const bool partial = sent != 0;
            if (partial) connection_.close();
            return std::unexpected(Error{
                *written == 0 ? ErrorCode::closed : ErrorCode::system,
                "MessageStream::send_for",
                *written == 0
                    ? (partial ? "zero-byte write; frame is incomplete after " + std::to_string(sent) + " bytes were sent"
                               : "zero-byte write before frame data was sent")
                    : "connection returned an invalid write count"});
        }
        sent += *written;
    }
    return {};
}

Result<std::optional<Frame>> MessageStream::receive_for(std::chrono::milliseconds timeout,
                                                        std::stop_token stop) {
    if (!ready_.empty()) {
        Frame frame = std::move(ready_.front());
        ready_.pop_front();
        return std::optional<Frame>(std::move(frame));
    }
    if (eof_) return std::optional<Frame>{};
    if (!connection_.open())
        return std::unexpected(Error{ErrorCode::closed, "MessageStream::receive_for", "connection is closed"});

    const auto deadline = Clock::now() + std::max(timeout, std::chrono::milliseconds::zero());
    std::array<std::byte, read_scratch_bytes> scratch{};
    for (;;) {
        auto read = connection_.read_some_for(scratch, remaining_until(deadline), stop);
        if (!read) {
            auto error = std::move(read.error());
            error.operation = "MessageStream::receive_for";
            if (error.code != ErrorCode::timeout && error.code != ErrorCode::would_block &&
                error.code != ErrorCode::interrupted) {
                connection_.close();
                eof_ = true;
            }
            return std::unexpected(std::move(error));
        }
        if (*read > scratch.size()) {
            connection_.close();
            eof_ = true;
            return std::unexpected(Error{ErrorCode::system, "MessageStream::receive_for",
                                         "connection returned an invalid read count"});
        }
        if (*read == 0) {
            auto finished = decoder_.finish();
            eof_ = true;
            connection_.close();
            if (!finished) {
                auto error = std::move(finished.error());
                error.operation = "MessageStream::receive_for";
                return std::unexpected(std::move(error));
            }
            return std::optional<Frame>{};
        }

        auto decoded = decoder_.push(::cx::Bytes(scratch).first(*read));
        if (!decoded) {
            auto error = std::move(decoded.error());
            error.operation = "MessageStream::receive_for";
            connection_.close();
            eof_ = true;
            return std::unexpected(std::move(error));
        }
        for (auto& frame : *decoded) ready_.push_back(std::move(frame));
        if (!ready_.empty()) {
            Frame frame = std::move(ready_.front());
            ready_.pop_front();
            return std::optional<Frame>(std::move(frame));
        }
    }
}

} // namespace cx::ipc
