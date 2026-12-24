// SPDX-License-Identifier: Apache-2.0
#include <cx/regex/line_stream.hpp>

#include <utility>

namespace cx {
namespace {

RegexLineStreamError line_failure(Utf8LineError error) {
    return {RegexLineStreamErrorCode::line_error, error, std::nullopt};
}

RegexLineStreamError regex_failure(RegexError error) {
    return {RegexLineStreamErrorCode::regex_error, std::nullopt, error};
}

RegexLineStreamError finished_failure(std::size_t offset) {
    return {RegexLineStreamErrorCode::already_finished,
            Utf8LineError(Utf8LineErrorCode::already_finished, offset), std::nullopt};
}

RegexLineCapture own_capture(const std::string& text, const RegexCapture& capture,
                             std::size_t line_offset) {
    if (!capture.matched)
        return {0, 0, false, {}};
    return {line_offset + capture.begin, line_offset + capture.end, true,
            text.substr(capture.begin, capture.end - capture.begin)};
}

} // namespace

Result<std::vector<RegexLineMatch>, RegexLineStreamError>
RegexLineStream::match_lines(std::vector<Utf8Line> lines) {
    std::vector<RegexLineMatch> output;
    for (const auto& line : lines) {
        auto matches = regex_.find_all(*TextView::check(line.text));
        if (!matches)
            return std::unexpected(regex_failure(matches.error()));

        for (const auto& match : *matches) {
            RegexLineMatch owned;
            owned.line_number = line_number_;
            owned.whole = own_capture(line.text, match.whole, line.byte_offset);
            owned.groups.reserve(match.groups.size());
            for (const auto& group : match.groups)
                owned.groups.push_back(own_capture(line.text, group, line.byte_offset));
            output.push_back(std::move(owned));
        }
        ++line_number_;
    }
    return output;
}

Result<std::vector<RegexLineMatch>, RegexLineStreamError>
RegexLineStream::push(Bytes chunk) {
    if (finished_)
        return std::unexpected(finished_failure(0));
    auto lines = lines_.push(chunk);
    if (!lines)
        return std::unexpected(line_failure(lines.error()));
    return match_lines(std::move(*lines));
}

Result<std::vector<RegexLineMatch>, RegexLineStreamError>
RegexLineStream::finish() {
    if (finished_)
        return std::unexpected(finished_failure(0));
    auto lines = lines_.finish();
    if (!lines)
        return std::unexpected(line_failure(lines.error()));
    finished_ = true;
    return match_lines(std::move(*lines));
}

} // namespace cx
