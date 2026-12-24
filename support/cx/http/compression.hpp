// SPDX-License-Identifier: Apache-2.0
#pragma once

#ifndef CX_HTTP_BUILDING_MODULE
#include <cx/http/codec.hpp>
#include <cx/http/body.hpp>
#include <cstddef>
#include <span>
#include <string>
#include <vector>
#endif

namespace cx::http {

using Bytes = std::span<const std::byte>;

enum class ContentCoding {
    identity,
    gzip,
    deflate,
};

enum class CompressionErrorCode {
    unsupported_coding,
    input_limit,
    output_limit,
    invalid_data,
    trailing_data,
    truncated,
    allocation,
    stream_error,
};

struct CompressionError {
    CompressionErrorCode code;
    std::string operation;
    int native_error = 0;
};

struct CompressionOptions {
    std::size_t max_input = 16u * 1024u * 1024u;
    std::size_t max_output = 16u * 1024u * 1024u;
    std::size_t chunk_bytes = 16u * 1024u;
    int level = -1;
    bool allow_multi_member = false;
};

Result<std::vector<std::byte>, CompressionError> inflate(
    Bytes input, ContentCoding coding, CompressionOptions options = {});

Result<std::vector<std::byte>, CompressionError> gzip_encode(
    Bytes input, CompressionOptions options = {});

} // namespace cx::http
