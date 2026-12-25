// SPDX-License-Identifier: Apache-2.0
#include <cx/regex/stream_matches.hpp>
#include <utility>

namespace cx {

StreamMatches::StreamMatches(CompiledPattern pattern, StreamMatchOptions options)
    : pattern_(std::move(pattern)), options_(options) {}

std::unexpected<StreamMatchError> StreamMatches::fail(StreamMatchErrorCode code,
    std::size_t offset, std::optional<PatternError> detail) {
    error_ = StreamMatchError{code, offset, std::move(detail)};
    return std::unexpected(*error_);
}

Result<StreamMatchedRecord, StreamMatchError> StreamMatches::emit(bool terminated, std::stop_token stop) {
    auto view = TextView::check(pending_);
    if (!view) return fail(StreamMatchErrorCode::invalid_utf8,
                           record_offset_ + view.error().byte_offset());
    StreamMatchedRecord record{record_offset_, {}, {}, terminated};
    std::size_t start = 0;
    for (;;) {
        auto found = pattern_.search(*view, start, stop);
        if (stop.stop_requested()) return fail(StreamMatchErrorCode::cancelled, record_offset_ + start);
        if (!found)
            return fail(StreamMatchErrorCode::pattern_error, record_offset_ + start,
                        std::move(found.error()));
        if (!*found) break;
        auto match = std::move(**found);
        const auto whole = match.whole;
        if (!whole.matched || whole.begin < start || whole.end < whole.begin ||
            whole.end > pending_.size())
            return fail(StreamMatchErrorCode::invalid_match, record_offset_ + start);
        // The engine must return byte offsets on UTF-8 scalar boundaries.
        auto boundary = [this](std::size_t i) {
            return i == pending_.size() ||
                (static_cast<unsigned char>(pending_[i]) & 0xc0u) != 0x80u;
        };
        if (!boundary(whole.begin) || !boundary(whole.end))
            return fail(StreamMatchErrorCode::invalid_match, record_offset_ + start);
        for (const auto& group : match.groups) {
            if (group.matched && (group.end < group.begin || group.end > pending_.size() ||
                                  !boundary(group.begin) || !boundary(group.end)))
                return fail(StreamMatchErrorCode::invalid_match, record_offset_ + start);
        }
        if (match_count_ >= options_.max_matches)
            return fail(StreamMatchErrorCode::match_limit, record_offset_ + whole.begin);
        ++match_count_;
        record.matches.push_back(std::move(match));
        if (whole.end != whole.begin) {
            start = whole.end;
        } else {
            if (whole.end == pending_.size()) break;
            start = whole.end + 1;
            while (start < pending_.size() && !boundary(start)) ++start;
        }
    }
    record.text = std::move(pending_);
    pending_.clear();
    return record;
}

Result<std::vector<StreamMatchedRecord>, StreamMatchError>
StreamMatches::feed(std::string_view bytes, std::stop_token stop) {
    if (error_) return std::unexpected(*error_);
    if (closed_) return std::unexpected(StreamMatchError{StreamMatchErrorCode::closed, consumed_, {}});
    std::vector<StreamMatchedRecord> records;
    if (stop.stop_requested()) return fail(StreamMatchErrorCode::cancelled, consumed_);
    for (char byte : bytes) {
        if (stop.stop_requested()) return fail(StreamMatchErrorCode::cancelled, consumed_);
        if (consumed_ >= options_.max_source_bytes)
            return fail(StreamMatchErrorCode::source_limit, consumed_);
        if (byte == '\n') {
            ++consumed_;
            auto record = emit(true, stop);
            if (!record) return std::unexpected(std::move(record.error()));
            records.push_back(std::move(*record));
            record_offset_ = consumed_;
        } else {
            if (pending_.size() >= options_.max_record_bytes)
                return fail(StreamMatchErrorCode::record_limit, consumed_);
            pending_.push_back(byte);
            ++consumed_;
        }
    }
    return records;
}

Result<std::vector<StreamMatchedRecord>, StreamMatchError> StreamMatches::finish(std::stop_token stop) {
    if (error_) return std::unexpected(*error_);
    std::vector<StreamMatchedRecord> records;
    if (closed_) return records;
    if (stop.stop_requested()) return fail(StreamMatchErrorCode::cancelled, consumed_);
    if (!pending_.empty()) {
        if (!options_.allow_final_unterminated)
            return fail(StreamMatchErrorCode::unterminated_record, record_offset_);
        auto record = emit(false, stop);
        if (!record) return std::unexpected(std::move(record.error()));
        records.push_back(std::move(*record));
    }
    closed_ = true;
    return records;
}

} // namespace cx
