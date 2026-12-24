// SPDX-License-Identifier: Apache-2.0
#include <cx/regex/linear_ops.hpp>

#include <utility>

namespace cx {
namespace {

using Error = LinearRegexOpsError;
using Code = LinearRegexOpsErrorCode;
using Status = std::expected<void, Error>;

Status check_stop(std::stop_token stop, std::size_t offset) {
    if (stop.stop_requested()) return std::unexpected(Error{Code::cancelled, offset, {}});
    return {};
}

// The callback receives only ordered, non-overlapping ranges in the input.
template<class Callback>
Status visit_matches(const LinearRegex& regex, std::string_view input,
                     LinearRegexOpsOptions options, std::stop_token stop,
                     Callback&& callback) {
    std::size_t pos = 0;
    std::size_t count = 0;
    for (;;) {
        if (auto status = check_stop(stop, pos); !status) return status;
        auto found = regex.search(input, pos, stop);
        if (!found) {
            const auto error = found.error();
            const auto code = error.code == LinearRegexErrorCode::cancelled
                ? Code::cancelled : Code::engine_error;
            return std::unexpected(Error{code, error.offset, error});
        }
        if (auto status = check_stop(stop, pos); !status) return status;
        if (!*found) return {};
        const auto match = **found;
        if (match.begin < pos || match.begin > match.end || match.end > input.size()) {
            const LinearRegexError error{LinearRegexErrorCode::invalid_range, pos};
            return std::unexpected(Error{Code::engine_error, pos, error});
        }
        if (count >= options.max_matches)
            return std::unexpected(Error{Code::match_limit, match.begin, {}});
        ++count;
        if (auto status = callback(match); !status) return status;
        if (match.begin == match.end) {
            if (match.end == input.size()) return check_stop(stop, match.end);
            pos = match.end + 1;
        } else {
            pos = match.end;
        }
    }
}

bool fits(std::size_t used, std::size_t added, std::size_t limit) {
    return used <= limit && added <= limit - used;
}

} // namespace

std::expected<std::vector<LinearRegexMatch>, LinearRegexOpsError>
linear_regex_find_all(const LinearRegex& regex, std::string_view input,
                      LinearRegexOpsOptions options, std::stop_token stop) {
    std::vector<LinearRegexMatch> matches;
    auto status = visit_matches(regex, input, options, stop, [&](LinearRegexMatch match) -> Status {
        if (matches.size() == matches.max_size())
            return std::unexpected(Error{Code::output_limit, match.begin, {}});
        matches.push_back(match);
        return {};
    });
    if (!status) return std::unexpected(status.error());
    return matches;
}

std::expected<std::vector<std::string>, LinearRegexOpsError>
linear_regex_split(const LinearRegex& regex, std::string_view input,
                   LinearRegexOpsOptions options, std::stop_token stop) {
    std::vector<std::string> parts;
    std::size_t copy_pos = 0;
    std::size_t total = 0;
    auto append_part = [&](std::size_t end) -> Status {
        if (auto status = check_stop(stop, copy_pos); !status) return status;
        const auto part = input.substr(copy_pos, end - copy_pos);
        if (!fits(total, part.size(), options.max_output_bytes) ||
            part.size() > std::string{}.max_size() || parts.size() == parts.max_size())
            return std::unexpected(Error{Code::output_limit, copy_pos, {}});
        parts.emplace_back(part);
        total += part.size();
        return {};
    };
    auto status = visit_matches(regex, input, options, stop, [&](LinearRegexMatch match) -> Status {
        if (auto result = append_part(match.begin); !result) return result;
        copy_pos = match.end;
        return {};
    });
    if (!status) return std::unexpected(status.error());
    if (auto result = append_part(input.size()); !result) return std::unexpected(result.error());
    return parts;
}

std::expected<std::string, LinearRegexOpsError>
linear_regex_replace(const LinearRegex& regex, std::string_view input,
                     LinearRegexReplacement replacement,
                     LinearRegexOpsOptions options, std::stop_token stop) {
    std::string output;
    std::size_t copy_pos = 0;
    const auto limit = options.max_output_bytes < output.max_size()
        ? options.max_output_bytes : output.max_size();
    auto append = [&](std::string_view bytes, std::size_t offset) -> Status {
        if (auto status = check_stop(stop, offset); !status) return status;
        if (!fits(output.size(), bytes.size(), limit))
            return std::unexpected(Error{Code::output_limit, offset, {}});
        output.append(bytes);
        return {};
    };
    auto status = visit_matches(regex, input, options, stop, [&](LinearRegexMatch match) -> Status {
        if (auto result = append(input.substr(copy_pos, match.begin - copy_pos), copy_pos); !result)
            return result;
        if (auto result = append(replacement.literal, match.begin); !result) return result;
        if (replacement.append_whole_match) {
            if (auto result = append(input.substr(match.begin, match.end - match.begin), match.begin);
                !result) return result;
        }
        copy_pos = match.end;
        return {};
    });
    if (!status) return std::unexpected(status.error());
    if (auto result = append(input.substr(copy_pos), copy_pos); !result)
        return std::unexpected(result.error());
    return output;
}

} // namespace cx
