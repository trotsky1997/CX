// SPDX-License-Identifier: Apache-2.0
#pragma once

#ifndef CX_REGEX_BUILDING_MODULE
#include <cx/regex/compiled_pattern.hpp>
#include <cstddef>
#include <optional>
#include <string>
#include <string_view>
#include <vector>
#endif

namespace cx {

struct StreamMatchOptions {
    std::size_t max_source_bytes = 4u * 1024u * 1024u;
    std::size_t max_record_bytes = 64u * 1024u;
    std::size_t max_matches = 4096;
    bool allow_final_unterminated = true;
};

enum class StreamMatchErrorCode {
    source_limit, record_limit, match_limit, invalid_utf8,
    unterminated_record, pattern_error, invalid_match, closed, cancelled
};

struct StreamMatchError {
    StreamMatchErrorCode code;
    std::size_t source_offset;
    std::optional<PatternError> pattern_error;
};

// Matches use byte offsets relative to text. Add source_offset to obtain
// absolute source byte offsets. Text and captures remain usable after feed.
struct StreamMatchedRecord {
    std::size_t source_offset;
    std::string text;
    std::vector<RegexMatch> matches;
    bool terminated;
};

// LF delimits records and is excluded from their text. CR is retained.
// Each complete record is searched independently, with non-overlapping matches.
// Anchors and lookaround see the complete record only. No match is emitted
// until LF or finish(). The supplied compiled pattern is owned by the stream.
class StreamMatches {
    CompiledPattern pattern_;
    StreamMatchOptions options_;
    std::string pending_;
    std::size_t consumed_ = 0;
    std::size_t record_offset_ = 0;
    std::size_t match_count_ = 0;
    bool closed_ = false;
    std::optional<StreamMatchError> error_;

    std::unexpected<StreamMatchError> fail(StreamMatchErrorCode code,
        std::size_t offset, std::optional<PatternError> detail = {});
    Result<StreamMatchedRecord, StreamMatchError> emit(bool terminated, std::stop_token stop);

public:
    explicit StreamMatches(CompiledPattern pattern, StreamMatchOptions options = {});
    StreamMatches(const StreamMatches&) = delete;
    StreamMatches& operator=(const StreamMatches&) = delete;
    StreamMatches(StreamMatches&&) = delete;
    StreamMatches& operator=(StreamMatches&&) = delete;

    // Chunks may split UTF-8 sequences. Only complete records are validated.
    // An error is terminal; records from that failing call are not returned.
    Result<std::vector<StreamMatchedRecord>, StreamMatchError> feed(std::string_view bytes, std::stop_token stop = {});
    // Idempotent after success. A nonempty pending record is handled according
    // to allow_final_unterminated. An empty stream has no records.
    Result<std::vector<StreamMatchedRecord>, StreamMatchError> finish(std::stop_token stop = {});
};

} // namespace cx
