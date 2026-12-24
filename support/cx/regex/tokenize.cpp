// SPDX-License-Identifier: Apache-2.0
#include <cx/regex/tokenize.hpp>

#include <algorithm>
#include <utility>

namespace cx {
namespace {

RegexCapture absolute_capture(RegexCapture capture, std::size_t offset) {
    if (capture.matched) {
        capture.begin += offset;
        capture.end += offset;
    } else {
        capture.begin = 0;
        capture.end = 0;
    }
    return capture;
}

} // namespace

std::variant<RegexTokenizer, TokenizeError> RegexTokenizer::compile(
    std::span<const TokenPattern> patterns, TokenizeLimits limits) {
    if (patterns.empty()) return TokenizeError{TokenizeErrorCode::empty_patterns};
    if (patterns.size() > limits.max_patterns)
        return TokenizeError{TokenizeErrorCode::pattern_limit};

    std::vector<Entry> entries;
    entries.reserve(patterns.size());
    for (std::size_t i = 0; i < patterns.size(); ++i) {
        const auto& pattern = patterns[i];
        if (pattern.name.empty())
            return TokenizeError{TokenizeErrorCode::invalid_name, 0, i, true};
        for (const auto& entry : entries) {
            if (entry.name == pattern.name)
                return TokenizeError{TokenizeErrorCode::duplicate_name, 0, i, true};
        }
        auto view=TextView::check(pattern.pattern);
        if(!view)return TokenizeError{TokenizeErrorCode::compile_error,0,i,true,{RegexErrorCode::invalid_pattern,view.error().byte_offset(),true}};
        auto compiled = Regex::compile(*view, pattern.options);
        if (!compiled) {
            TokenizeError error{TokenizeErrorCode::compile_error, 0, i, true};
            error.regex_error = compiled.error();
            return error;
        }
        entries.push_back(Entry{std::string(pattern.name),
                                std::move(*compiled)});
    }
    return RegexTokenizer(std::move(entries), limits);
}

TokenizeResult RegexTokenizer::tokenize(std::string_view input) const {
    if (input.size() > limits_.max_input_bytes)
        return TokenizeError{TokenizeErrorCode::input_limit};
    auto source=TextView::check(input);
    if(!source)return TokenizeError{TokenizeErrorCode::regex_error,source.error().byte_offset(),0,false,{RegexErrorCode::invalid_range,source.error().byte_offset(),true}};
    TokenList tokens;
    std::size_t offset = 0;
    std::size_t attempts = 0;
    while (offset < input.size()) {
        if (tokens.size() >= limits_.max_tokens)
            return TokenizeError{TokenizeErrorCode::token_limit, offset};

        std::size_t best_length = 0;
        std::size_t best_index = 0;
        std::size_t empty_index = 0;
        bool saw_empty = false;
        RegexMatch best_match;
        for (std::size_t i = 0; i < entries_.size(); ++i) {
            const auto& regex = entries_[i].regex;
            // Full matching candidate prefixes handles alternatives such as
            // a|ab, whose ordinary search may return the shorter alternative.
            // Lengths no greater than the current winner cannot improve it.
            std::size_t length = std::min(input.size()-offset,regex.options().max_input_bytes);
            for (;;) {
                if (length <= best_length && best_length != 0) break;
                if (attempts >= limits_.max_match_attempts)
                    return TokenizeError{TokenizeErrorCode::attempt_limit, offset, i, true};
                auto candidate_view=source->slice_bytes(offset,length);
                if(!candidate_view){if(!length)break;--length;continue;}
                ++attempts;
                auto matched = regex.full_match(*candidate_view);
                if (!matched) {
                    TokenizeError error{TokenizeErrorCode::regex_error, offset, i, true};
                    error.regex_error = matched.error();
                    return error;
                }
                auto& candidate = *matched;
                if (candidate) {
                    if (length == 0) {
                        if (!saw_empty) empty_index = i;
                        saw_empty = true;
                    } else {
                        best_length = length;
                        best_index = i;
                        best_match = std::move(*candidate);
                    }
                    break;
                }
                if (length == 0) break;
                --length;
            }
        }
        if (best_length == 0) {
            if (saw_empty)
                return TokenizeError{TokenizeErrorCode::zero_length, offset, empty_index, true};
            return TokenizeError{TokenizeErrorCode::no_match, offset};
        }
        RegexToken token;
        token.name = entries_[best_index].name;
        token.pattern_index = best_index;
        token.whole = absolute_capture(best_match.whole, offset);
        token.groups.reserve(best_match.groups.size());
        for (auto group : best_match.groups)
            token.groups.push_back(absolute_capture(group, offset));
        tokens.push_back(std::move(token));
        offset += best_length;
    }
    return tokens;
}

} // namespace cx
