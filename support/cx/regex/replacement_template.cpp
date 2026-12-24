// SPDX-License-Identifier: Apache-2.0
#include <cx/regex/replacement_template.hpp>

#include <limits>
#include <utility>

namespace cx {
namespace {

ReplacementTemplateError error(ReplacementTemplateErrorCode code,
                               std::size_t offset, bool has_offset = true,
                               std::size_t index = 0, bool has_index = false) {
    return ReplacementTemplateError{code, offset, has_offset, index, has_index};
}

bool append_bounded(std::string& output, std::string_view value, std::size_t limit) {
    if (value.size() > limit - output.size()) return false;
    output.append(value.data(), value.size());
    return true;
}

ReplacementError legacy_error(const ReplacementTemplateError& failure,
                              std::string_view source = {}) {
    ReplacementErrorCode code = ReplacementErrorCode::invalid_reference;
    switch (failure.code) {
    case ReplacementTemplateErrorCode::capture_index_overflow:
        code = ReplacementErrorCode::index_overflow; break;
    case ReplacementTemplateErrorCode::unmatched_capture:
        code = ReplacementErrorCode::unmatched_capture; break;
    case ReplacementTemplateErrorCode::invalid_match:
        code = ReplacementErrorCode::invalid_range; break;
    case ReplacementTemplateErrorCode::input_limit:
        code = ReplacementErrorCode::input_limit; break;
    case ReplacementTemplateErrorCode::output_limit:
        code = ReplacementErrorCode::output_limit; break;
    case ReplacementTemplateErrorCode::invalid_capture_reference:
        if (failure.offset < source.size() && source.size() - failure.offset > 3 &&
            source[failure.offset + 1] == '{') {
            const auto begin = failure.offset + 2;
            const auto close = source.find('}', begin);
            if (close != std::string_view::npos && close != begin &&
                (source[begin] < '0' || source[begin] > '9'))
                code = ReplacementErrorCode::unknown_name;
        }
        break;
    default: break;
    }
    return {code, failure.offset, failure.capture_index, failure.has_capture_index};
}

} // namespace

Result<ReplacementTemplate, ReplacementTemplateError> ReplacementTemplate::compile(
    TextView source) {
    const std::string_view text = source.utf8();
    ReplacementTemplate result;
    std::string literal;
    std::size_t literal_offset = 0;
    auto flush_literal = [&] {
        if (!literal.empty()) {
            result.parts_.push_back(Part{PartKind::literal, std::move(literal), 0, literal_offset});
            literal.clear();
        }
    };

    for (std::size_t i = 0; i < text.size();) {
        if (text[i] != '$') {
            if (literal.empty()) literal_offset = i;
            literal.push_back(text[i++]);
            continue;
        }
        const std::size_t dollar = i++;
        if (i == text.size()) return std::unexpected(error(ReplacementTemplateErrorCode::invalid_template, dollar));
        const char next = text[i++];
        if (next == '$') {
            if (literal.empty()) literal_offset = dollar;
            literal.push_back('$');
            continue;
        }
        std::size_t index = 0;
        if (next == '&') {
            index = 0;
        } else if (next >= '0' && next <= '9') {
            index = static_cast<std::size_t>(next - '0');
            while (i < text.size() && text[i] >= '0' && text[i] <= '9') {
                const std::size_t digit = static_cast<std::size_t>(text[i] - '0');
                if (index > (std::numeric_limits<std::size_t>::max() - digit) / 10)
                    return std::unexpected(error(ReplacementTemplateErrorCode::capture_index_overflow, dollar));
                index = index * 10 + digit;
                ++i;
            }
        } else if (next == '{') {
            if (i == text.size() || text[i] < '0' || text[i] > '9')
                return std::unexpected(error(ReplacementTemplateErrorCode::invalid_capture_reference, dollar));
            index = 0;
            while (i < text.size() && text[i] >= '0' && text[i] <= '9') {
                const std::size_t digit = static_cast<std::size_t>(text[i] - '0');
                if (index > (std::numeric_limits<std::size_t>::max() - digit) / 10)
                    return std::unexpected(error(ReplacementTemplateErrorCode::capture_index_overflow, dollar));
                index = index * 10 + digit;
                ++i;
            }
            if (i == text.size() || text[i] != '}')
                return std::unexpected(error(ReplacementTemplateErrorCode::invalid_capture_reference, dollar));
            ++i;
        } else {
            return std::unexpected(error(ReplacementTemplateErrorCode::invalid_template, dollar));
        }
        flush_literal();
        result.parts_.push_back(Part{PartKind::capture, {}, index, dollar});
    }
    flush_literal();
    return result;
}

Result<std::string, ReplacementTemplateError> ReplacementTemplate::expand(
    const RegexMatch& match, std::string_view input, std::size_t max_output_bytes,
    MissingCapturePolicy missing) const {
    if (!match.whole.matched || match.whole.begin > match.whole.end ||
        match.whole.end > input.size())
        return std::unexpected(error(ReplacementTemplateErrorCode::invalid_match, 0, false));
    std::string output;
    auto capture_at = [&](std::size_t index) -> const RegexCapture* {
        if (index == 0) return &match.whole;
        if (index > match.groups.size()) return nullptr;
        return &match.groups[index - 1];
    };
    for (const Part& part : parts_) {
        if (part.kind == PartKind::literal) {
            if (!append_bounded(output, part.literal, max_output_bytes))
                return std::unexpected(error(ReplacementTemplateErrorCode::output_limit, part.source_offset));
            continue;
        }
        const RegexCapture* capture = capture_at(part.capture_index);
        if (!capture)
            return std::unexpected(error(ReplacementTemplateErrorCode::capture_out_of_range,
                                          part.source_offset, true, part.capture_index, true));
        if (!capture->matched) {
            if (missing == MissingCapturePolicy::error)
                return std::unexpected(error(ReplacementTemplateErrorCode::unmatched_capture,
                                              part.source_offset, true, part.capture_index, true));
            continue;
        }
        if (capture->begin > capture->end || capture->end > input.size())
            return std::unexpected(error(ReplacementTemplateErrorCode::invalid_match,
                                          part.source_offset, true, part.capture_index, true));
        const std::string_view value = input.substr(capture->begin, capture->end - capture->begin);
        if (!append_bounded(output, value, max_output_bytes))
            return std::unexpected(error(ReplacementTemplateErrorCode::output_limit,
                                          part.source_offset, true, part.capture_index, true));
    }
    return output;
}

ReplacementTemplate::ParseResult ReplacementTemplate::parse(TextView source) {
    auto result = compile(source);
    if (!result) return legacy_error(result.error(), source.utf8());
    return std::move(*result);
}

ReplacementTemplate::ParseResult ReplacementTemplate::parse(std::string_view source) {
    const auto checked = TextView::check(source);
    if (!checked)
        return ReplacementError{ReplacementErrorCode::invalid_reference, checked.error().byte_offset()};
    return parse(*checked);
}

ReplacementTemplate::ExpandResult ReplacementTemplate::expand(
    TextView input, const RegexMatch& match, ReplacementOptions options) const {
    auto result = expand(match, input.utf8(), options.max_output_bytes, options.unmatched);
    if (!result) return legacy_error(result.error());
    return std::move(*result);
}

ReplacementTemplate::ExpandResult ReplacementTemplate::expand(
    std::string_view input, const RegexMatch& match, ReplacementOptions options) const {
    const auto checked = TextView::check(input);
    if (!checked)
        return ReplacementError{ReplacementErrorCode::invalid_range, checked.error().byte_offset()};
    return expand(*checked, match, options);
}

Result<std::string, ReplacementSearchError> replace_template(
    const Regex& regex, TextView input, const ReplacementTemplate& replacement,
    std::size_t max_replacements, MissingCapturePolicy missing) {
    const auto bytes = input.utf8();
    const auto& options = regex.options();
    auto regex_failure = [](RegexError failure) {
        return std::unexpected(ReplacementSearchError(failure));
    };
    if (bytes.size() > options.max_input_bytes)
        return regex_failure({RegexErrorCode::input_limit, options.max_input_bytes, true});
    std::string output;
    std::size_t copied = 0, search = 0, count = 0;
    while (!max_replacements || count < max_replacements) {
        auto found = regex.search(input, search);
        if (!found) return regex_failure(found.error());
        if (!*found) break;
        const auto& match = **found;
        const auto begin = match.whole.begin, end = match.whole.end;
        if (!match.whole.matched || begin < search || begin < copied ||
            end < begin || end > bytes.size())
            return regex_failure({RegexErrorCode::invalid_range, begin, true});
        if (count >= options.max_matches)
            return regex_failure({RegexErrorCode::match_limit, begin, true});
        if (match.groups.size() > options.max_captures)
            return regex_failure({RegexErrorCode::capture_limit, begin, true});
        if (!append_bounded(output, bytes.substr(copied, begin - copied), options.max_output_bytes))
            return regex_failure({RegexErrorCode::output_limit, begin, true});
        auto expanded = replacement.expand(match, bytes, options.max_output_bytes - output.size(), missing);
        if (!expanded) return std::unexpected(ReplacementSearchError(expanded.error()));
        output.append(*expanded);
        ++count;
        copied = end;
        if (begin != end) { search = end; continue; }
        if (end == bytes.size()) break;
        search = end + 1;
        while (search < bytes.size() && detail::is_utf8_continuation_char(bytes[search])) ++search;
    }
    if (!append_bounded(output, bytes.substr(copied), options.max_output_bytes))
        return regex_failure({RegexErrorCode::output_limit, copied, true});
    return output;
}

} // namespace cx
