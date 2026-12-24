// SPDX-License-Identifier: Apache-2.0
#pragma once

#include <cx/http/http2_message.hpp>
#include <cx/http/http2_response.hpp>
#include <cstddef>
#include <cstdint>
#include <expected>
#include <optional>
#include <string_view>

namespace cx::http {

enum class Http2ResponseLengthErrorCode {
    invalid_content_length,
    conflicting_content_length,
    forbidden_content_length,
    forbidden_body,
    length_overflow,
    content_length_mismatch
};

struct Http2ResponseLengthError {
    Http2ResponseLengthErrorCode code;
    bool operator==(const Http2ResponseLengthError&) const = default;
};

// Tracks payload bytes accepted for transmission. Call accept_payload only
// after the transport accepts those bytes, then call finish at end of stream.
// HEAD permits the representation Content-Length but accepts no payload.
class Http2ResponseLength {
public:
    static std::expected<Http2ResponseLength, Http2ResponseLengthError>
    create(const Response& response, std::string_view request_method);

    std::expected<void, Http2ResponseLengthError>
    accept_payload(std::size_t bytes);

    std::expected<void, Http2ResponseLengthError> finish() const;

    std::uint64_t accepted_payload_bytes() const noexcept { return accepted_; }
    std::optional<std::uint64_t> declared_length() const noexcept { return declared_; }

private:
    Http2ResponseLength(std::optional<std::uint64_t> declared, bool body_forbidden)
        : declared_(declared), body_forbidden_(body_forbidden) {}

    std::optional<std::uint64_t> declared_;
    std::uint64_t accepted_ = 0;
    bool body_forbidden_ = false;
};

} // namespace cx::http
