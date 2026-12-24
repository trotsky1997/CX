// SPDX-License-Identifier: Apache-2.0

#include <cx/regex.hpp>

#include <cstddef>
#include <expected>
#include <memory>
#include <optional>
#include <regex>
#include <string_view>
#include <utility>
#include <vector>

namespace cx {
namespace {

std::string dotall_pattern(std::string_view pattern) {
    std::string result;
    result.reserve(pattern.size());
    bool in_class=false;
    for (std::size_t i=0;i<pattern.size();++i) {
        const char ch=pattern[i];
        if (ch=='\\') {
            result.push_back(ch);
            if (i+1<pattern.size()) result.push_back(pattern[++i]);
        } else if (ch=='[' && !in_class) {
            in_class=true; result.push_back(ch);
        } else if (ch==']' && in_class) {
            in_class=false; result.push_back(ch);
        } else if (ch=='.' && !in_class) result+="[\\s\\S]";
        else result.push_back(ch);
    }
    return result;
}

RegexErrorCode map_compile_error(std::regex_constants::error_type code) noexcept {
    switch (code) {
        case std::regex_constants::error_collate:
        case std::regex_constants::error_ctype:
        case std::regex_constants::error_escape:
        case std::regex_constants::error_backref:
        case std::regex_constants::error_brack:
        case std::regex_constants::error_paren:
        case std::regex_constants::error_brace:
        case std::regex_constants::error_badbrace:
        case std::regex_constants::error_range:
        case std::regex_constants::error_badrepeat:
            return RegexErrorCode::invalid_pattern;
        case std::regex_constants::error_space:
        case std::regex_constants::error_complexity:
        case std::regex_constants::error_stack:
        default:
            return RegexErrorCode::engine_error;
    }
}

RegexCapture to_capture(const std::csub_match& sub, const char* base) noexcept {
    if (!sub.matched) {
        return RegexCapture{};
    }
    return RegexCapture{
        static_cast<std::size_t>(sub.first - base),
        static_cast<std::size_t>(sub.second - base),
        true,
    };
}

Result<std::string_view, RegexError> validate_input(const RegexOptions* options,
                                                    TextView input) noexcept {
    if (!options) {
        return std::unexpected(RegexError{RegexErrorCode::invalid_regex, 0, false});
    }
    const std::string_view input_sv = input.utf8();
    if (input_sv.size() > options->max_input_bytes) {
        return std::unexpected(RegexError{RegexErrorCode::input_limit, 0, false});
    }
    return input_sv;
}

Result<RegexMatch, RegexError> build_match(const std::cmatch& match,
                                           const char* base,
                                           std::size_t max_captures) {
    if (match.empty()) {
        return std::unexpected(RegexError{RegexErrorCode::engine_error, 0, false});
    }
    const std::size_t group_count = match.size() - 1;
    if (group_count > max_captures) {
        return std::unexpected(RegexError{RegexErrorCode::capture_limit, 0, false});
    }

    RegexMatch out;
    out.whole = to_capture(match[0], base);
    out.groups.reserve(group_count);
    for (std::size_t i = 1; i < match.size(); ++i) {
        out.groups.push_back(to_capture(match[i], base));
    }
    return out;
}

} // namespace

struct Regex::Impl {
    std::regex regex;
    RegexOptions options;
};

Regex::Regex(std::unique_ptr<Impl> impl) noexcept : impl_(std::move(impl)) {}

Regex::~Regex() = default;

Regex::Regex(Regex&&) noexcept = default;

Regex& Regex::operator=(Regex&&) noexcept = default;

const RegexOptions& Regex::options() const noexcept {
    static const RegexOptions kDefaultOptions{};
    return impl_ ? impl_->options : kDefaultOptions;
}

Result<Regex, RegexError> Regex::compile(TextView pattern, RegexOptions options) {
    const std::string_view pattern_sv = pattern.utf8();
    if (pattern_sv.size() > options.max_pattern_bytes) {
        return std::unexpected(RegexError{RegexErrorCode::pattern_limit, 0, false});
    }

    auto flags = std::regex_constants::ECMAScript;
    if (options.ignore_case) {
        flags |= std::regex_constants::icase;
    }
    if (options.multiline) {
        flags |= std::regex_constants::multiline;
    }

    try {
        const auto rewritten = options.dot_matches_newline ? dotall_pattern(pattern_sv) : std::string(pattern_sv);
        std::regex compiled(rewritten.data(), rewritten.size(), flags);
        if (compiled.mark_count() > options.max_captures) {
            return std::unexpected(RegexError{RegexErrorCode::capture_limit, 0, false});
        }
        return Regex(std::make_unique<Impl>(Impl{std::move(compiled), options}));
    } catch (const std::regex_error& err) {
        return std::unexpected(RegexError{map_compile_error(err.code()), 0, false});
    }
}

Result<std::optional<RegexMatch>, RegexError> Regex::full_match(TextView input) const {
    auto validated = validate_input(impl_ ? &impl_->options : nullptr, input);
    if (!validated) {
        return std::unexpected(validated.error());
    }
    const std::string_view input_sv = *validated;
    const char* first = input_sv.data() ? input_sv.data() : "";
    const char* last = first + input_sv.size();

    std::cmatch match;
    bool matched = false;
    try {
        matched = std::regex_match(first, last, match, impl_->regex);
    } catch (const std::regex_error&) {
        return std::unexpected(RegexError{RegexErrorCode::engine_error, 0, false});
    }

    if (!matched) {
        return std::optional<RegexMatch>{std::nullopt};
    }

    auto built = build_match(match, first, impl_->options.max_captures);
    if (!built) {
        return std::unexpected(built.error());
    }
    return std::optional<RegexMatch>{std::move(*built)};
}

Result<std::optional<RegexMatch>, RegexError> Regex::search(TextView input,
                                                           std::size_t start) const {
    auto validated = validate_input(impl_ ? &impl_->options : nullptr, input);
    if (!validated) {
        return std::unexpected(validated.error());
    }
    const std::string_view input_sv = *validated;
    if (start > input_sv.size()) {
        return std::unexpected(RegexError{RegexErrorCode::invalid_range, start, true});
    }

    const char* first = input_sv.data() ? input_sv.data() : "";
    const char* last = first + input_sv.size();
    const auto flags = start > 0
        ? std::regex_constants::match_prev_avail
        : std::regex_constants::match_default;

    std::cmatch match;
    bool matched = false;
    try {
        matched = std::regex_search(first + start, last, match, impl_->regex, flags);
    } catch (const std::regex_error&) {
        return std::unexpected(RegexError{RegexErrorCode::engine_error, 0, false});
    }

    if (!matched) {
        return std::optional<RegexMatch>{std::nullopt};
    }

    auto built = build_match(match, first, impl_->options.max_captures);
    if (!built) {
        return std::unexpected(built.error());
    }
    return std::optional<RegexMatch>{std::move(*built)};
}

} // namespace cx
