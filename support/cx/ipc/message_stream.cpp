// SPDX-License-Identifier: Apache-2.0
#include "frame.hpp"

#include <array>
#include <utility>

namespace cx::ipc {
namespace {
constexpr std::size_t read_scratch_bytes = 16u * 1024u;

Error with_progress(Error error, std::size_t sent) {
    error.operation = "MessageStream::send";
    error.message += "; frame is incomplete after " + std::to_string(sent) + " bytes were sent";
    return error;
}
} // namespace

Result<void> MessageStream::send(const Frame& frame) {
    if (!connection_.open())
        return std::unexpected(Error{ErrorCode::closed, "MessageStream::send", "connection is closed"});

    auto encoded = encode_frame(frame, limits_);
    if (!encoded) return std::unexpected(std::move(encoded.error()));

    const auto bytes = encoded->bytes();
    std::size_t sent = 0;
    while (sent < bytes.size()) {
        auto written = connection_.write_some(bytes.subspan(sent));
        if (!written) {
            auto error = std::move(written.error());
            if (sent != 0) {
                connection_.close();
                return std::unexpected(with_progress(std::move(error), sent));
            }
            error.operation = "MessageStream::send";
            return std::unexpected(std::move(error));
        }
        if (*written == 0 || *written > bytes.size() - sent) {
            const bool partial = sent != 0;
            if (partial) connection_.close();
            return std::unexpected(Error{
                *written == 0 ? ErrorCode::closed : ErrorCode::system,
                "MessageStream::send",
                *written == 0
                    ? (partial ? "zero-byte write; frame is incomplete after " + std::to_string(sent) + " bytes were sent"
                               : "zero-byte write before frame data was sent")
                    : "connection returned an invalid write count"});
        }
        sent += *written;
    }
    return {};
}

Result<std::optional<Frame>> MessageStream::receive() {
    if (!ready_.empty()) {
        Frame frame = std::move(ready_.front());
        ready_.pop_front();
        return std::optional<Frame>(std::move(frame));
    }
    if (eof_) return std::optional<Frame>{};
    if (!connection_.open())
        return std::unexpected(Error{ErrorCode::closed, "MessageStream::receive", "connection is closed"});

    std::array<std::byte, read_scratch_bytes> scratch{};
    for (;;) {
        auto read = connection_.read_some(scratch);
        if (!read) {
            auto error = std::move(read.error());
            error.operation = "MessageStream::receive";
            return std::unexpected(std::move(error));
        }
        if (*read > scratch.size()) {
            connection_.close();
            return std::unexpected(Error{ErrorCode::system, "MessageStream::receive", "connection returned an invalid read count"});
        }
        if (*read == 0) {
            auto finished = decoder_.finish();
            eof_ = true;
            connection_.close();
            if (!finished) {
                auto error = std::move(finished.error());
                error.operation = "MessageStream::receive";
                return std::unexpected(std::move(error));
            }
            return std::optional<Frame>{};
        }

        auto decoded = decoder_.push(::cx::Bytes(scratch).first(*read));
        if (!decoded) {
            auto error = std::move(decoded.error());
            error.operation = "MessageStream::receive";
            connection_.close();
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

void MessageStream::close() noexcept {
    connection_.close();
    ready_.clear();
    eof_ = true;
}

} // namespace cx::ipc
