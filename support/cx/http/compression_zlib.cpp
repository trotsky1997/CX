// SPDX-License-Identifier: Apache-2.0
#include <cx/http/compression.hpp>

#include <zlib.h>

#include <algorithm>
#include <cstddef>
#include <expected>
#include <limits>
#include <span>
#include <string>
#include <utility>
#include <vector>

namespace cx::http {
namespace {

constexpr std::size_t kDefaultChunkBytes = 16u * 1024u;
constexpr std::size_t kMaxScratchBytes = 1024u * 1024u;

[[nodiscard]] std::unexpected<CompressionError> make_error(
    CompressionErrorCode code, std::string operation, int native_error = 0) {
    return std::unexpected(CompressionError{code, std::move(operation), native_error});
}

[[nodiscard]] std::size_t effective_scratch_size(const CompressionOptions& options) {
    std::size_t chunk = options.chunk_bytes == 0 ? kDefaultChunkBytes : options.chunk_bytes;
    chunk = std::min(chunk, kMaxScratchBytes);
    if (options.max_output == 0) {
        return 1;
    }
    return std::min(chunk, options.max_output);
}

[[nodiscard]] std::size_t compute_out_cap(
    std::size_t scratch_size, std::size_t produced_total, std::size_t max_output) {
    const std::size_t remaining_out = max_output - produced_total;
    if (remaining_out == 0) {
        return 1;
    }
    const std::size_t max_u = static_cast<std::size_t>(std::numeric_limits<uInt>::max());
    return std::min(scratch_size, std::min(remaining_out, max_u));
}

[[nodiscard]] uInt compute_in_chunk(std::size_t remaining_in) {
    const std::size_t max_u = static_cast<std::size_t>(std::numeric_limits<uInt>::max());
    return static_cast<uInt>(std::min(remaining_in, max_u));
}

[[nodiscard]] std::unexpected<CompressionError> map_zlib_error(
    int rc, std::string operation, bool at_eof) {
    switch (rc) {
    case Z_MEM_ERROR:
        return make_error(CompressionErrorCode::allocation, std::move(operation), rc);
    case Z_DATA_ERROR:
    case Z_NEED_DICT:
        return make_error(CompressionErrorCode::invalid_data, std::move(operation), rc);
    case Z_BUF_ERROR:
        return make_error(
            at_eof ? CompressionErrorCode::truncated : CompressionErrorCode::stream_error,
            std::move(operation),
            rc);
    default:
        return make_error(CompressionErrorCode::stream_error, std::move(operation), rc);
    }
}

struct InflateStream {
    z_stream stream{};
    bool initialized = false;

    InflateStream() = default;
    InflateStream(const InflateStream&) = delete;
    InflateStream& operator=(const InflateStream&) = delete;

    ~InflateStream() {
        if (initialized) {
            ::inflateEnd(&stream);
        }
    }

    int init(int window_bits) {
        stream.zalloc = Z_NULL;
        stream.zfree = Z_NULL;
        stream.opaque = Z_NULL;
        const int rc = ::inflateInit2(&stream, window_bits);
        if (rc == Z_OK) {
            initialized = true;
        }
        return rc;
    }
};

struct DeflateStream {
    z_stream stream{};
    bool initialized = false;

    DeflateStream() = default;
    DeflateStream(const DeflateStream&) = delete;
    DeflateStream& operator=(const DeflateStream&) = delete;

    ~DeflateStream() {
        if (initialized) {
            ::deflateEnd(&stream);
        }
    }

    int init(int level, int window_bits) {
        stream.zalloc = Z_NULL;
        stream.zfree = Z_NULL;
        stream.opaque = Z_NULL;
        const int rc = ::deflateInit2(
            &stream, level, Z_DEFLATED, window_bits, 8, Z_DEFAULT_STRATEGY);
        if (rc == Z_OK) {
            initialized = true;
        }
        return rc;
    }
};

} // namespace

Result<std::vector<std::byte>, CompressionError> inflate(
    Bytes input, ContentCoding coding, CompressionOptions options) {
    if (input.size() > options.max_input) {
        return make_error(CompressionErrorCode::input_limit, "inflate");
    }

    int window_bits = 0;
    switch (coding) {
    case ContentCoding::identity:
        if (input.size() > options.max_output) {
            return make_error(CompressionErrorCode::output_limit, "inflate");
        }
        return std::vector<std::byte>(input.begin(), input.end());
    case ContentCoding::gzip:
        window_bits = 15 + 16;
        break;
    case ContentCoding::deflate:
        window_bits = 15;
        break;
    default:
        return make_error(CompressionErrorCode::unsupported_coding, "inflate");
    }

    InflateStream state;
    const int init_rc = state.init(window_bits);
    if (init_rc != Z_OK) {
        return make_error(
            init_rc == Z_MEM_ERROR ? CompressionErrorCode::allocation
                                   : CompressionErrorCode::stream_error,
            "inflateInit2",
            init_rc);
    }

    std::vector<std::byte> output;
    std::vector<std::byte> scratch(effective_scratch_size(options));
    std::size_t input_offset = 0;
    const std::size_t input_size = input.size();

    for (;;) {
        const std::size_t remaining_in = input_size - input_offset;
        const uInt chunk_in = compute_in_chunk(remaining_in);
        const std::size_t out_cap =
            compute_out_cap(scratch.size(), output.size(), options.max_output);

        state.stream.next_in = (chunk_in == 0 || input.data() == nullptr)
            ? Z_NULL
            : reinterpret_cast<Bytef*>(const_cast<std::byte*>(input.data() + input_offset));
        state.stream.avail_in = chunk_in;
        state.stream.next_out = reinterpret_cast<Bytef*>(scratch.data());
        state.stream.avail_out = static_cast<uInt>(out_cap);

        const int rc = ::inflate(&state.stream, Z_NO_FLUSH);

        if (state.stream.avail_in > chunk_in ||
            static_cast<std::size_t>(state.stream.avail_out) > out_cap) {
            return make_error(CompressionErrorCode::stream_error, "inflate", rc);
        }

        const std::size_t consumed = static_cast<std::size_t>(chunk_in - state.stream.avail_in);
        input_offset += consumed;
        const std::size_t produced = out_cap - static_cast<std::size_t>(state.stream.avail_out);

        if (produced > options.max_output - output.size()) {
            return make_error(CompressionErrorCode::output_limit, "inflate");
        }
        if (produced > 0) {
            output.insert(output.end(), scratch.data(), scratch.data() + produced);
        }

        if (rc == Z_STREAM_END) {
            if (input_offset < input_size) {
                if (coding == ContentCoding::gzip && options.allow_multi_member) {
                    const int reset_rc = ::inflateReset(&state.stream);
                    if (reset_rc != Z_OK) {
                        return make_error(
                            reset_rc == Z_MEM_ERROR ? CompressionErrorCode::allocation
                                                    : CompressionErrorCode::stream_error,
                            "inflateReset",
                            reset_rc);
                    }
                    continue;
                }
                return make_error(CompressionErrorCode::trailing_data, "inflate");
            }
            return output;
        }

        if (rc == Z_OK) {
            if (consumed == 0 && produced == 0) {
                return make_error(
                    input_offset == input_size ? CompressionErrorCode::truncated
                                               : CompressionErrorCode::stream_error,
                    "inflate",
                    rc);
            }
            continue;
        }

        return map_zlib_error(rc, "inflate", input_offset == input_size);
    }
}

Result<std::vector<std::byte>, CompressionError> gzip_encode(
    Bytes input, CompressionOptions options) {
    if (input.size() > options.max_input) {
        return make_error(CompressionErrorCode::input_limit, "gzip_encode");
    }
    if (options.level < -1 || options.level > 9) {
        return make_error(CompressionErrorCode::stream_error, "deflateInit2", Z_STREAM_ERROR);
    }

    DeflateStream state;
    const int init_rc = state.init(options.level, 15 + 16);
    if (init_rc != Z_OK) {
        return make_error(
            init_rc == Z_MEM_ERROR ? CompressionErrorCode::allocation
                                   : CompressionErrorCode::stream_error,
            "deflateInit2",
            init_rc);
    }

    std::vector<std::byte> output;
    std::vector<std::byte> scratch(effective_scratch_size(options));
    std::size_t input_offset = 0;
    const std::size_t input_size = input.size();

    for (;;) {
        const std::size_t remaining_in = input_size - input_offset;
        const uInt chunk_in = compute_in_chunk(remaining_in);
        const int flush =
            (static_cast<std::size_t>(chunk_in) == remaining_in) ? Z_FINISH : Z_NO_FLUSH;
        const std::size_t out_cap =
            compute_out_cap(scratch.size(), output.size(), options.max_output);

        state.stream.next_in = (chunk_in == 0 || input.data() == nullptr)
            ? Z_NULL
            : reinterpret_cast<Bytef*>(const_cast<std::byte*>(input.data() + input_offset));
        state.stream.avail_in = chunk_in;
        state.stream.next_out = reinterpret_cast<Bytef*>(scratch.data());
        state.stream.avail_out = static_cast<uInt>(out_cap);

        const int rc = ::deflate(&state.stream, flush);

        if (state.stream.avail_in > chunk_in ||
            static_cast<std::size_t>(state.stream.avail_out) > out_cap) {
            return make_error(CompressionErrorCode::stream_error, "deflate", rc);
        }

        const std::size_t consumed = static_cast<std::size_t>(chunk_in - state.stream.avail_in);
        input_offset += consumed;
        const std::size_t produced = out_cap - static_cast<std::size_t>(state.stream.avail_out);

        if (produced > options.max_output - output.size()) {
            return make_error(CompressionErrorCode::output_limit, "gzip_encode");
        }
        if (produced > 0) {
            output.insert(output.end(), scratch.data(), scratch.data() + produced);
        }

        if (rc == Z_STREAM_END) {
            if (input_offset != input_size) {
                return make_error(CompressionErrorCode::stream_error, "deflate", rc);
            }
            return output;
        }

        if (rc == Z_OK) {
            if (consumed == 0 && produced == 0) {
                return make_error(CompressionErrorCode::stream_error, "deflate", rc);
            }
            continue;
        }

        return map_zlib_error(rc, "deflate", false);
    }
}

} // namespace cx::http
