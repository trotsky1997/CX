// SPDX-License-Identifier: Apache-2.0

#include <cx/regex.hpp>

#include <cstddef>
#include <expected>
#include <limits>
#include <optional>
#include <string>
#include <string_view>
#include <utility>
#include <vector>

namespace cx {
namespace {

// TextView is validated; an empty match advances one Unicode scalar, not one byte.
std::size_t next_scalar(std::string_view input, std::size_t position) noexcept {
    ++position;
    while (position < input.size() && (static_cast<unsigned char>(input[position]) & 0xc0u) == 0x80u)
        ++position;
    return position;
}

[[nodiscard]] bool checked_add(std::size_t a, std::size_t b, std::size_t& out) noexcept {
    if (a > std::numeric_limits<std::size_t>::max() - b) {
        return false;
    }
    out = a + b;
    return true;
}

[[nodiscard]] bool append_bounded(std::string& out,
                                  std::string_view chunk,
                                  std::size_t max_output_bytes) {
    std::size_t next_size = 0;
    if (!checked_add(out.size(), chunk.size(), next_size) || next_size > max_output_bytes) {
        return false;
    }
    out.append(chunk);
    return true;
}

[[nodiscard]] std::optional<RegexError> validate_match(const RegexMatch& match,
                                                       std::size_t search_pos,
                                                       std::size_t input_size,
                                                       std::size_t max_captures) noexcept {
    if (!match.whole.matched || match.whole.begin < search_pos ||
        match.whole.begin > match.whole.end || match.whole.end > input_size) {
        return RegexError{RegexErrorCode::engine_error, search_pos, true};
    }
    if (match.groups.size() > max_captures) {
        return RegexError{RegexErrorCode::capture_limit, match.whole.begin, true};
    }
    for (const RegexCapture& cap : match.groups) {
        if (cap.matched && (cap.begin > cap.end || cap.end > input_size)) {
            return RegexError{RegexErrorCode::engine_error, match.whole.begin, true};
        }
    }
    return std::nullopt;
}

struct ReplacementOp {
    enum class Kind : unsigned char { literal, whole, capture };
    Kind kind = Kind::literal;
    std::size_t begin = 0;
    std::size_t end = 0;
    std::size_t index = 0;
};

Result<std::vector<ReplacementOp>, RegexError> parse_replacement(std::string_view rep, const NamedRegex* names) {
    std::vector<ReplacementOp> ops;
    std::size_t lit_begin = 0;
    std::size_t i = 0;

    auto flush_literal = [&](std::size_t lit_end) {
        if (lit_end <= lit_begin) {
            return;
        }
        if (!ops.empty() && ops.back().kind == ReplacementOp::Kind::literal &&
            ops.back().end == lit_begin) {
            ops.back().end = lit_end;
        } else {
            ops.push_back(ReplacementOp{ReplacementOp::Kind::literal, lit_begin, lit_end, 0});
        }
    };

    while (i < rep.size()) {
        if (rep[i] != '$') {
            ++i;
            continue;
        }
        flush_literal(i);
        if (i + 1 >= rep.size()) {
            return std::unexpected(RegexError{RegexErrorCode::invalid_range, i, true});
        }
        const char next = rep[i + 1];
        if (next == '$') {
            // Point literal slice at the second '$' so adjacent text merges cleanly.
            lit_begin = i + 1;
            i += 2;
        } else if (next == '&') {
            ops.push_back(ReplacementOp{ReplacementOp::Kind::whole, 0, 0, 0});
            i += 2;
            lit_begin = i;
        } else if (next == '<' || next == '{') {
            const auto close=rep.find(next=='<'?'>':'}',i+2);
            if (!names || close==std::string_view::npos || close==i+2)
                return std::unexpected(RegexError{RegexErrorCode::invalid_range,i,true});
            const auto group=names->group_index(rep.substr(i+2,close-i-2));
            if (!group || *group==0)
                return std::unexpected(RegexError{RegexErrorCode::invalid_range,i,true});
            ops.push_back(ReplacementOp{ReplacementOp::Kind::capture,i,close+1,*group});
            i=close+1;
            lit_begin=i;
        } else if (next >= '0' && next <= '9') {
            std::size_t j = i + 1;
            std::size_t index = 0;
            while (j < rep.size() && rep[j] >= '0' && rep[j] <= '9') {
                const std::size_t digit = static_cast<std::size_t>(rep[j] - '0');
                if (index <= 99) {
                    index = index * 10 + digit;
                }
                ++j;
            }
            if (index == 0 || index > 99) {
                return std::unexpected(RegexError{RegexErrorCode::invalid_range, i, true});
            }
            ops.push_back(ReplacementOp{ReplacementOp::Kind::capture, i, j, index});
            i = j;
            lit_begin = i;
        } else {
            return std::unexpected(RegexError{RegexErrorCode::invalid_range, i, true});
        }
    }
    flush_literal(rep.size());
    return ops;
}

} // namespace

Result<std::vector<RegexMatch>, RegexError> Regex::find_all(TextView input) const {
    const RegexOptions& opts = options();
    const std::string_view input_sv = input.utf8();
    if (input_sv.size() > opts.max_input_bytes) {
        return std::unexpected(RegexError{RegexErrorCode::input_limit, opts.max_input_bytes, true});
    }

    std::vector<RegexMatch> matches;
    std::size_t search_pos = 0;
    while (true) {
        auto found = search(input, search_pos);
        if (!found) {
            return std::unexpected(found.error());
        }
        if (!found->has_value()) {
            break;
        }

        RegexMatch match = std::move(**found);
        if (auto err = validate_match(match, search_pos, input_sv.size(), opts.max_captures)) {
            return std::unexpected(*err);
        }
        if (matches.size() >= opts.max_matches) {
            return std::unexpected(RegexError{RegexErrorCode::match_limit, match.whole.begin, true});
        }

        const std::size_t match_begin = match.whole.begin;
        const std::size_t match_end = match.whole.end;
        matches.push_back(std::move(match));

        if (match_begin == match_end) {
            if (match_end >= input_sv.size()) {
                break;
            }
            search_pos = next_scalar(input_sv, match_end);
        } else {
            search_pos = match_end;
        }
    }
    return matches;
}

Result<std::vector<std::string>, RegexError> Regex::split(TextView input,
                                                          std::size_t max_parts) const {
    const RegexOptions& opts = options();
    const std::string_view input_sv = input.utf8();
    if (input_sv.size() > opts.max_input_bytes) {
        return std::unexpected(RegexError{RegexErrorCode::input_limit, opts.max_input_bytes, true});
    }

    std::vector<std::string> parts;
    std::size_t total_output_bytes = 0;
    std::size_t copy_pos = 0;
    std::size_t search_pos = 0;
    std::size_t match_count = 0;

    auto push_part = [&](std::size_t begin, std::size_t end) -> std::optional<RegexError> {
        const std::string_view slice = input_sv.substr(begin, end - begin);
        std::size_t next_total = 0;
        if (!checked_add(total_output_bytes, slice.size(), next_total) ||
            next_total > opts.max_output_bytes) {
            return RegexError{RegexErrorCode::output_limit, begin, true};
        }
        total_output_bytes = next_total;
        parts.emplace_back(slice);
        return std::nullopt;
    };

    const bool has_part_limit = (max_parts > 0);
    const std::size_t max_splits = has_part_limit ? (max_parts - 1) : 0;

    while (!has_part_limit || match_count < max_splits) {
        auto found = search(input, search_pos);
        if (!found) {
            return std::unexpected(found.error());
        }
        if (!found->has_value()) {
            break;
        }

        const RegexMatch& match = **found;
        if (auto err = validate_match(match, search_pos, input_sv.size(), opts.max_captures)) {
            return std::unexpected(*err);
        }
        if (match_count >= opts.max_matches) {
            return std::unexpected(RegexError{RegexErrorCode::match_limit, match.whole.begin, true});
        }

        if (auto err = push_part(copy_pos, match.whole.begin)) {
            return std::unexpected(*err);
        }
        ++match_count;
        copy_pos = match.whole.end;

        if (match.whole.begin == match.whole.end) {
            if (match.whole.end >= input_sv.size()) {
                break;
            }
            search_pos = next_scalar(input_sv, match.whole.end);
        } else {
            search_pos = match.whole.end;
        }
    }

    if (auto err = push_part(copy_pos, input_sv.size())) {
        return std::unexpected(*err);
    }
    return parts;
}

namespace {
Result<std::string, RegexError> replace_regex(const Regex& regex, TextView input, TextView replacement,
                                               std::size_t max_replacements, const NamedRegex* names) {
    const RegexOptions& opts = regex.options();
    const std::string_view input_sv = input.utf8();
    if (input_sv.size() > opts.max_input_bytes) {
        return std::unexpected(RegexError{RegexErrorCode::input_limit, opts.max_input_bytes, true});
    }

    const std::string_view rep_sv = replacement.utf8();
    auto parsed_ops = parse_replacement(rep_sv,names);
    if (!parsed_ops) {
        return std::unexpected(parsed_ops.error());
    }
    const std::vector<ReplacementOp>& ops = *parsed_ops;

    std::string out;
    std::size_t copy_pos = 0;
    std::size_t search_pos = 0;
    std::size_t match_count = 0;
    const bool has_replacement_limit = (max_replacements > 0);

    while (!has_replacement_limit || match_count < max_replacements) {
        auto found = regex.search(input, search_pos);
        if (!found) {
            return std::unexpected(found.error());
        }
        if (!found->has_value()) {
            break;
        }

        const RegexMatch& match = **found;
        if (auto err = validate_match(match, search_pos, input_sv.size(), opts.max_captures)) {
            return std::unexpected(*err);
        }
        if (match_count >= opts.max_matches) {
            return std::unexpected(RegexError{RegexErrorCode::match_limit, match.whole.begin, true});
        }

        const std::string_view prefix = input_sv.substr(copy_pos, match.whole.begin - copy_pos);
        if (!append_bounded(out, prefix, opts.max_output_bytes)) {
            return std::unexpected(RegexError{RegexErrorCode::output_limit, copy_pos, true});
        }

        for (const ReplacementOp& op : ops) {
            std::string_view piece;
            switch (op.kind) {
            case ReplacementOp::Kind::literal:
                piece = rep_sv.substr(op.begin, op.end - op.begin);
                break;
            case ReplacementOp::Kind::whole:
                piece = input_sv.substr(match.whole.begin, match.whole.end - match.whole.begin);
                break;
            case ReplacementOp::Kind::capture:
                if (op.index > match.groups.size()) {
                    return std::unexpected(
                        RegexError{RegexErrorCode::invalid_range, op.begin, true});
                }
                {
                    const RegexCapture& cap = match.groups[op.index - 1];
                    if (cap.matched) {
                        piece = input_sv.substr(cap.begin, cap.end - cap.begin);
                    }
                }
                break;
            }
            if (!append_bounded(out, piece, opts.max_output_bytes)) {
                return std::unexpected(
                    RegexError{RegexErrorCode::output_limit, match.whole.begin, true});
            }
        }

        ++match_count;
        copy_pos = match.whole.end;

        if (match.whole.begin == match.whole.end) {
            if (match.whole.end >= input_sv.size()) {
                break;
            }
            search_pos = next_scalar(input_sv, match.whole.end);
        } else {
            search_pos = match.whole.end;
        }
    }

    const std::string_view suffix = input_sv.substr(copy_pos);
    if (!append_bounded(out, suffix, opts.max_output_bytes)) {
        return std::unexpected(RegexError{RegexErrorCode::output_limit, copy_pos, true});
    }
    return out;
}

} // namespace

Result<std::string, RegexError> Regex::replace(TextView input, TextView replacement, std::size_t limit) const {
    return replace_regex(*this,input,replacement,limit,nullptr);
}

Result<std::string, RegexError> NamedRegex::replace(TextView input,TextView replacement,std::size_t limit) const {
    return replace_regex(regex_,input,replacement,limit,this);
}

} // namespace cx
