// SPDX-License-Identifier: Apache-2.0
#pragma once

#ifndef CX_HTTP_BUILDING_MODULE
#include <cx/core/prelude.hpp>
#include "codec.hpp"
#include <cstddef>
#include <cstdint>
#include <optional>
#include <string>
#include <vector>
#endif

namespace cx::http {

struct BodyOptions {
    std::size_t max_decoded_bytes = 16u * 1024u * 1024u;
    std::size_t max_chunk_line_bytes = 4096;
    std::size_t max_trailer_bytes = 16u * 1024u;
    std::size_t max_trailer_fields = 64;
};

enum class BodyErrorCode {
    invalid_plan,
    decoded_limit,
    malformed_chunk_size,
    chunk_size_overflow,
    malformed_chunk_data,
    malformed_trailer,
    trailer_limit,
    early_eof,
    bytes_after_message,
    already_failed,
    already_complete,
    text_invalid
};
struct BodyError { BodyErrorCode code; };
struct BodyStep {
    std::size_t consumed = 0;
    std::size_t produced = 0;
    bool complete = false;
};

class BodyDecoder {
public:
    explicit BodyDecoder(BodyPlan, BodyOptions = {});
    Result<BodyStep, BodyError> feed(Bytes, bool eof = false);
    // Transfer the bytes decoded since the previous drain while keeping the framing state.
    std::vector<std::byte> take_available();
    std::vector<std::byte> take_bytes() &&;
    Result<Text, BodyError> take_text() &&;
private:
    enum class State { fixed, close_delimited, size_line, data, data_cr, data_lf,
                       trailer_line, complete, failed, taken };
    BodyPlan plan_;
    BodyOptions options_;
    State state_;
    std::uint64_t remaining_ = 0;
    std::size_t decoded_bytes_ = 0;
    std::size_t line_bytes_ = 0, trailer_bytes_ = 0, trailer_fields_ = 0;
    std::string line_;
    std::vector<std::byte> output_;
    BodyErrorCode failure_ = BodyErrorCode::already_failed;
};

} // namespace cx::http
