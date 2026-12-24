// SPDX-License-Identifier: Apache-2.0
#pragma once

#ifndef CX_HTTP_BUILDING_MODULE
#include <cx/core/prelude.hpp>
#include "headers.hpp"
#include <cstddef>
#include <cstdint>
#include <optional>
#include <span>
#include <string>
#include <string_view>
#endif

namespace cx::http {

enum class Framing { none, content_length, chunked, close_delimited };

struct BodyPlan {
    Framing framing = Framing::none;
    std::uint64_t length = 0;
};

struct HeadOptions {
    std::size_t max_head_bytes = 64u * 1024u;
    std::size_t max_line_bytes = 8u * 1024u;
    std::size_t max_fields = 128;
    std::size_t max_field_bytes = 16u * 1024u;
};

enum class ProtocolErrorCode {
    limit_exceeded,
    malformed_line,
    malformed_version,
    malformed_method,
    malformed_target,
    malformed_status,
    malformed_header,
    invalid_content_length,
    conflicting_content_length,
    unsupported_transfer_encoding,
    ambiguous_framing,
    invalid_framing
};
struct ProtocolError { ProtocolErrorCode code; };

struct RequestHead {
    std::string method, target, version;
    Headers headers;
    std::size_t consumed = 0;
    BodyPlan body;
};
struct ResponseHead {
    unsigned status = 0;
    std::string reason, version;
    Headers headers;
    std::size_t consumed = 0;
    BodyPlan body;
};

Result<std::optional<RequestHead>, ProtocolError> parse_request_head(Bytes, HeadOptions = {});
Result<std::optional<ResponseHead>, ProtocolError> parse_response_head(Bytes, HeadOptions = {});

struct SerializeError { ProtocolErrorCode code; };
Result<std::string, SerializeError> serialize_request_head(std::string_view method,
    std::string_view target, std::string_view version, const Headers&);
Result<std::string, SerializeError> serialize_response_head(unsigned status,
    std::string_view reason, std::string_view version, const Headers&);

} // namespace cx::http
