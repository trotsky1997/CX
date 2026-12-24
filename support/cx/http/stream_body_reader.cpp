// SPDX-License-Identifier: Apache-2.0
#include <cx/http/stream_body_reader.hpp>

#include <expected>
#include <utility>

namespace cx::http {

StreamBodyReader::StreamBodyReader(BodyPlan plan, StreamBodyOptions options,
                                   std::stop_token stop)
    : decoder_(plan, options.body), options_(options), stop_(stop) {}

bool StreamBodyReader::complete() const noexcept {
    return state_ == State::complete;
}

bool StreamBodyReader::failed() const noexcept {
    return state_ == State::failed;
}

Result<StreamBodyStep, StreamBodyError>
StreamBodyReader::feed(Bytes input, bool eof) {
    if (state_ == State::complete)
        return std::unexpected(StreamBodyError{StreamBodyErrorCode::already_complete});
    if (state_ == State::failed)
        return std::unexpected(StreamBodyError{StreamBodyErrorCode::already_failed});
    if (stop_.stop_requested()) {
        state_ = State::failed;
        return std::unexpected(StreamBodyError{StreamBodyErrorCode::cancelled});
    }
    if (options_.max_feed_bytes == 0) {
        state_ = State::failed;
        return std::unexpected(StreamBodyError{StreamBodyErrorCode::invalid_options});
    }
    // Reject oversized input before changing decoder state. The caller can
    // retry with smaller spans, preserving the original EOF indication.
    if (input.size() > options_.max_feed_bytes)
        return std::unexpected(StreamBodyError{StreamBodyErrorCode::input_limit});

    auto step = decoder_.feed(input, eof);
    if (!step) {
        state_ = State::failed;
        return std::unexpected(StreamBodyError{StreamBodyErrorCode::body_error,
                                               step.error().code});
    }
    if (step->complete) {
        const auto remaining = input.subspan(step->consumed);
        tail_.assign(remaining.begin(), remaining.end());
        state_ = State::complete;
    }
    return StreamBodyStep{step->consumed, step->produced, step->complete};
}

Result<std::vector<std::byte>, StreamBodyError> StreamBodyReader::take_bytes() {
    if (state_ != State::complete || body_taken_) {
        return std::unexpected(StreamBodyError{state_ == State::failed
            ? StreamBodyErrorCode::already_failed : StreamBodyErrorCode::already_complete});
    }
    body_taken_ = true;
    return std::move(decoder_).take_bytes();
}

Result<std::vector<std::byte>, StreamBodyError> StreamBodyReader::take_tail() {
    if (state_ != State::complete) {
        return std::unexpected(StreamBodyError{state_ == State::failed
            ? StreamBodyErrorCode::already_failed : StreamBodyErrorCode::already_complete});
    }
    return std::exchange(tail_, {});
}

} // namespace cx::http
