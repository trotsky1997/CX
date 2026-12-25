#pragma once
// SPDX-License-Identifier: Apache-2.0

#ifndef CX_HTTP_BUILDING_MODULE
#include "cx/core/prelude.hpp"
#include "cx/http/headers.hpp"
#endif

#include <cstddef>
#include <expected>
#include <span>
#include <string_view>
#include <vector>

namespace cx::http {

enum class ChunkError {
    already_finished,
    encoder_failed,
    chunk_too_large,
    payload_limit_exceeded,
    output_limit_exceeded,
    too_many_chunks,
    invalid_trailer_name,
    invalid_trailer_value,
    too_many_trailers,
    trailers_too_large,
};

enum class ChunkState {
    writing,
    finished,
    failed,
};

struct ChunkOptions {
    std::size_t max_chunk_bytes = 1'048'576;
    std::size_t max_payload_bytes = 67'108'864;
    std::size_t max_encoded_bytes = 71'303'168;
    std::size_t max_chunks = 65'536;
    std::size_t max_trailer_fields = 64;
    std::size_t max_trailer_bytes = 16'384;
};

/// Bounded in-memory HTTP/1.1 chunked transfer-coding encoder.
///
/// Callers feed payload slices via write_chunk() and emit the terminal
/// zero-length chunk and optional trailers once via finish().
/// Empty write_chunk() calls while in ChunkState::writing are an explicit
/// no-op returning an empty byte vector so they never accidentally emit "0\r\n".
/// Any call after finish() succeeds or after any error is rejected.
class ChunkEncoder {
public:
    explicit ChunkEncoder(ChunkOptions options = {}) noexcept : options_(options) {}

    Result<std::vector<std::byte>, ChunkError> write_chunk(std::span<const std::byte> data);
    Result<std::vector<std::byte>, ChunkError> finish(Headers trailers = Headers{});

    ChunkState state() const noexcept { return state_; }
    bool is_finished() const noexcept { return state_ == ChunkState::finished; }
    bool has_failed() const noexcept { return state_ == ChunkState::failed; }

    std::size_t chunk_count() const noexcept { return chunk_count_; }
    std::size_t payload_bytes() const noexcept { return payload_bytes_; }
    std::size_t encoded_bytes() const noexcept { return encoded_bytes_; }
    const ChunkOptions& options() const noexcept { return options_; }

private:
    ChunkOptions options_;
    ChunkState state_ = ChunkState::writing;
    std::size_t chunk_count_ = 0;
    std::size_t payload_bytes_ = 0;
    std::size_t encoded_bytes_ = 0;
};

std::string_view to_string(ChunkError error) noexcept;

} // namespace cx::http
