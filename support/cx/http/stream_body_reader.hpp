// SPDX-License-Identifier: Apache-2.0
#pragma once

#ifndef CX_HTTP_BUILDING_MODULE
#include <cx/http/body.hpp>
#endif

#include <cstddef>
#include <span>
#include <stop_token>
#include <vector>

namespace cx::http {

struct StreamBodyOptions {
    BodyOptions body{};
    std::size_t max_feed_bytes = 64u * 1024u;
};

enum class StreamBodyErrorCode {
    invalid_options,
    input_limit,
    cancelled,
    body_error,
    already_complete,
    already_failed
};

struct StreamBodyError {
    StreamBodyErrorCode code;
    BodyErrorCode body_code = BodyErrorCode::already_failed;
};

struct StreamBodyStep {
    std::size_t consumed = 0;
    std::size_t produced = 0;
    bool complete = false;
};

/// Incrementally decodes one HTTP body. The reader owns any bytes supplied
/// after the body boundary. Feed sizes and decoded body size are bounded.
/// Cancellation is checked before each feed and permanently stops the reader.
/// The reader is synchronous and requires external synchronization.
class StreamBodyReader {
public:
    explicit StreamBodyReader(BodyPlan plan, StreamBodyOptions options = {},
                              std::stop_token stop = {});

    StreamBodyReader(const StreamBodyReader&) = delete;
    StreamBodyReader& operator=(const StreamBodyReader&) = delete;

    Result<StreamBodyStep, StreamBodyError> feed(Bytes input, bool eof = false);
    [[nodiscard]] bool complete() const noexcept;
    [[nodiscard]] bool failed() const noexcept;

    /// Move out the decoded body after successful completion, once.
    Result<std::vector<std::byte>, StreamBodyError> take_bytes();

    /// Move out bytes belonging to the next message after completion.
    Result<std::vector<std::byte>, StreamBodyError> take_tail();

private:
    enum class State { reading, complete, failed };
    BodyDecoder decoder_;
    StreamBodyOptions options_;
    std::stop_token stop_;
    State state_ = State::reading;
    bool body_taken_ = false;
    std::vector<std::byte> tail_;
};

} // namespace cx::http
