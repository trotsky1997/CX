// SPDX-License-Identifier: Apache-2.0
#pragma once

#include <cx/http/exchange.hpp>
#include <cx/http/hpack.hpp>
#include <cstddef>
#include <expected>
#include <span>
#include <string>
#include <vector>

namespace cx::http {

enum class Http2MessageErrorCode {
    invalid_name,
    invalid_value,
    unknown_pseudo_header,
    pseudo_header_order,
    duplicate_pseudo_header,
    missing_pseudo_header,
    unsupported_connect,
    invalid_method,
    invalid_scheme,
    invalid_path,
    invalid_authority,
    authority_mismatch,
    connection_specific_header,
    invalid_te,
    invalid_content_length,
    conflicting_content_length,
    content_length_mismatch,
    invalid_status,
    forbidden_content_length,
    invalid_connection_option,
    header_limit
};

struct Http2MessageError {
    Http2MessageErrorCode code;
    // Index in the input field list or response headers. The input size
    // denotes an error involving a missing field or the complete message.
    std::size_t field_index = 0;
    bool operator==(const Http2MessageError&) const = default;
};

template<class T>
using Http2MessageResult = std::expected<T, Http2MessageError>;

// Request owns its method, target, headers and body. Scheme and authority are
// retained separately because the HTTP/1 Request type has no such members.
struct Http2Request {
    Request request;
    std::string scheme;
    std::string authority;
};

// Convert a complete, decoded request. The body is copied and its size is
// checked against Content-Length when present. Classic and extended CONNECT
// are explicitly unsupported. The target is the :path value and the version
// is HTTP/2.0. A missing Host is synthesized from :authority.
Http2MessageResult<Http2Request>
request_from_http2(std::span<const hpack::Field> fields,
                   std::span<const std::byte> body = {});

// Produce an owning HPACK field list for the response head. This does not
// consume the body, stream, or completion callback. Connection-specific
// headers and fields nominated by Connection are removed. Field names are
// lowercased and :status is always first. Content-Length syntax and duplicate
// values are checked; body-length enforcement belongs to the stream writer,
// which knows the request method and whether a body will be transmitted.
Http2MessageResult<std::vector<hpack::Field>>
response_to_http2(const Response& response);

} // namespace cx::http
