// SPDX-License-Identifier: Apache-2.0
#include "text_line_selection.hpp"

#include <limits>
#include <string>
#include <string_view>
#include <utility>

namespace cx {
namespace {

struct InspectedLine {
    std::size_t line{};
    TextByteRange content_bytes{};
    TextByteRange full_bytes{};
    std::size_t utf16_length{};
    LineTerminator terminator{LineTerminator::none};
    TextView content{};
};

[[nodiscard]] constexpr TextLineSelectionError
make_error(TextLineSelectionErrorCode code, TextLineSelectionOperation operation,
           std::size_t offset, std::size_t line) noexcept {
    return TextLineSelectionError{code, operation, offset, line};
}

[[nodiscard]] Result<void, TextLineSelectionError>
validate_newline_policy(NewlinePolicy policy, TextLineSelectionOperation op) noexcept {
    switch (policy) {
    case NewlinePolicy::preserve:
    case NewlinePolicy::lf:
    case NewlinePolicy::crlf:
        return {};
    }
    return std::unexpected(make_error(
        TextLineSelectionErrorCode::invalid_newline_policy, op,
        static_cast<std::size_t>(policy), 0));
}

[[nodiscard]] Result<void, TextLineSelectionError>
validate_line_range_policy(LineRangePolicy policy, TextLineSelectionOperation op) noexcept {
    switch (policy) {
    case LineRangePolicy::exclusive_trailing_column_zero:
    case LineRangePolicy::inclusive_end_line:
        return {};
    }
    return std::unexpected(make_error(
        TextLineSelectionErrorCode::invalid_line_range_policy, op,
        static_cast<std::size_t>(policy), 0));
}

[[nodiscard]] constexpr std::string_view
join_separator(LineTerminator original, NewlinePolicy policy) noexcept {
    switch (policy) {
    case NewlinePolicy::lf:
        return "\n";
    case NewlinePolicy::crlf:
        return "\r\n";
    case NewlinePolicy::preserve:
        return original == LineTerminator::crlf ? std::string_view("\r\n")
                                                : std::string_view("\n");
    }
    return "\n";
}

[[nodiscard]] Result<SourcePosition, TextLineSelectionError>
resolve_byte_endpoint(const TextLineMap &map, std::size_t offset,
                      TextLineSelectionOperation op) {
    if (offset > map.byte_size()) {
        return std::unexpected(
            make_error(TextLineSelectionErrorCode::offset_out_of_range, op, offset, 0));
    }
    const auto pos = map.position_at(offset);
    if (pos) {
        return *pos;
    }
    if (pos.error().kind() == SourceLineErrorCode::out_of_range) {
        return std::unexpected(
            make_error(TextLineSelectionErrorCode::offset_out_of_range, op, offset, 0));
    }
    const std::string_view utf8 = map.utf8();
    if (offset > 0 && offset < utf8.size() && utf8[offset - 1] == '\r' &&
        utf8[offset] == '\n') {
        const auto prev = map.position_at(offset - 1);
        const std::size_t line = prev ? prev->line : 0;
        return std::unexpected(
            make_error(TextLineSelectionErrorCode::inside_crlf, op, offset, line));
    }
    // Validated UTF-8 guarantees walking backward from a continuation byte
    // reaches the scalar lead byte on the same line.
    std::size_t lead = offset;
    while (lead > 0 && detail::is_utf8_continuation_char(utf8[lead])) {
        --lead;
    }
    const auto lead_pos = map.position_at(lead);
    const std::size_t line = lead_pos ? lead_pos->line : 0;
    return std::unexpected(
        make_error(TextLineSelectionErrorCode::invalid_utf8_boundary, op, offset, line));
}

[[nodiscard]] Result<std::size_t, TextLineSelectionError>
resolve_position_endpoint(const TextLineMap &map, SourcePosition pos,
                          TextLineSelectionOperation op) {
    if (pos.line >= map.line_count()) {
        return std::unexpected(
            make_error(TextLineSelectionErrorCode::line_out_of_range, op, pos.line, pos.line));
    }
    const auto byte = map.byte_at(pos);
    if (byte) {
        return *byte;
    }
    if (byte.error().kind() == SourceLineErrorCode::invalid_boundary) {
        return std::unexpected(make_error(
            TextLineSelectionErrorCode::inside_surrogate_pair, op, pos.character, pos.line));
    }
    return std::unexpected(make_error(
        TextLineSelectionErrorCode::column_out_of_range, op, pos.character, pos.line));
}

[[nodiscard]] Result<TextSourceRange, TextLineSelectionError>
resolve_byte_pair(const TextLineMap &map, TextByteRange range,
                  TextLineSelectionOperation op) {
    const auto start = resolve_byte_endpoint(map, range.begin, op);
    if (!start) {
        return std::unexpected(start.error());
    }
    const auto end = resolve_byte_endpoint(map, range.end, op);
    if (!end) {
        return std::unexpected(end.error());
    }
    if (range.begin > range.end) {
        return std::unexpected(make_error(
            TextLineSelectionErrorCode::invalid_range, op, range.begin, start->line));
    }
    return TextSourceRange{*start, *end};
}

[[nodiscard]] Result<TextByteRange, TextLineSelectionError>
resolve_position_pair(const TextLineMap &map, TextSourceRange range,
                      TextLineSelectionOperation op) {
    const auto begin = resolve_position_endpoint(map, range.start, op);
    if (!begin) {
        return std::unexpected(begin.error());
    }
    const auto end = resolve_position_endpoint(map, range.end, op);
    if (!end) {
        return std::unexpected(end.error());
    }
    if (range.start.line > range.end.line ||
        (range.start.line == range.end.line && range.start.character > range.end.character)) {
        return std::unexpected(make_error(
            TextLineSelectionErrorCode::invalid_range, op, range.start.character,
            range.start.line));
    }
    return TextByteRange{*begin, *end};
}

[[nodiscard]] Result<InspectedLine, TextLineSelectionError>
inspect_line(const TextLineMap &map, std::size_t line, TextLineSelectionOperation op) {
    if (line >= map.line_count()) {
        return std::unexpected(
            make_error(TextLineSelectionErrorCode::line_out_of_range, op, line, line));
    }
    const auto content = map.line_text(line);
    if (!content) {
        return std::unexpected(
            make_error(TextLineSelectionErrorCode::line_out_of_range, op, line, line));
    }
    const auto begin_byte = map.byte_at(SourcePosition{line, 0});
    if (!begin_byte) {
        return std::unexpected(
            make_error(TextLineSelectionErrorCode::line_out_of_range, op, line, line));
    }
    const std::size_t content_begin = *begin_byte;
    const std::size_t content_end = content_begin + content->byte_size();
    const auto end_pos = map.position_at(content_end);
    if (!end_pos) {
        return std::unexpected(make_error(
            TextLineSelectionErrorCode::invalid_utf8_boundary, op, content_end, line));
    }
    std::size_t full_end = content_end;
    LineTerminator terminator = LineTerminator::none;
    if (line + 1 < map.line_count()) {
        const auto next_begin = map.byte_at(SourcePosition{line + 1, 0});
        if (!next_begin) {
            return std::unexpected(make_error(
                TextLineSelectionErrorCode::line_out_of_range, op, line + 1, line + 1));
        }
        full_end = *next_begin;
        terminator =
            (full_end - content_end == 2) ? LineTerminator::crlf : LineTerminator::lf;
    }
    return InspectedLine{
        .line = line,
        .content_bytes = TextByteRange{content_begin, content_end},
        .full_bytes = TextByteRange{content_begin, full_end},
        .utf16_length = end_pos->character,
        .terminator = terminator,
        .content = *content,
    };
}

[[nodiscard]] Result<SelectedLine, TextLineSelectionError>
build_selected_line(const TextLineMap &map, std::size_t line, TextLineSelectionOperation op) {
    const auto inspected = inspect_line(map, line, op);
    if (!inspected) {
        return std::unexpected(inspected.error());
    }
    auto owned = map.range_text(inspected->content_bytes.begin, inspected->content_bytes.end);
    if (!owned) {
        return std::unexpected(make_error(
            TextLineSelectionErrorCode::invalid_utf8_boundary, op,
            inspected->content_bytes.begin, line));
    }
    return SelectedLine{
        .line = inspected->line,
        .content_bytes = inspected->content_bytes,
        .full_bytes = inspected->full_bytes,
        .utf16_length = inspected->utf16_length,
        .terminator = inspected->terminator,
        .text = std::move(*owned),
    };
}

[[nodiscard]] Result<LineIndexRange, TextLineSelectionError>
validate_line_index_range(const TextLineMap &map, LineIndexRange lines,
                          TextLineSelectionOperation op) noexcept {
    const std::size_t total = map.line_count();
    if (lines.begin_line > total) {
        return std::unexpected(make_error(
            TextLineSelectionErrorCode::line_out_of_range, op, lines.begin_line,
            lines.begin_line));
    }
    if (lines.end_line > total) {
        return std::unexpected(make_error(
            TextLineSelectionErrorCode::line_out_of_range, op, lines.end_line,
            lines.end_line));
    }
    if (lines.begin_line > lines.end_line) {
        return std::unexpected(make_error(
            TextLineSelectionErrorCode::invalid_range, op, lines.begin_line,
            lines.begin_line));
    }
    return lines;
}

[[nodiscard]] constexpr LineIndexRange
line_range_from_positions(SourcePosition start, SourcePosition end,
                          LineRangePolicy policy) noexcept {
    std::size_t end_line = end.line + 1;
    if (policy == LineRangePolicy::exclusive_trailing_column_zero &&
        end.line > start.line && end.character == 0) {
        end_line = end.line;
    }
    return LineIndexRange{start.line, end_line};
}

[[nodiscard]] Result<void, TextLineSelectionError>
add_checked(std::size_t &total, std::size_t delta, std::size_t line,
            TextLineSelectionOperation op) noexcept {
    if (delta > std::numeric_limits<std::size_t>::max() - total) {
        return std::unexpected(make_error(
            TextLineSelectionErrorCode::size_overflow, op, total, line));
    }
    total += delta;
    return {};
}

template <typename ContentFn, typename TermFn, typename LineIndexFn>
[[nodiscard]] Result<Text, TextLineSelectionError>
join_sequence(std::size_t count, NewlinePolicy policy, TextLineSelectionOperation op,
              ContentFn &&get_content, TermFn &&get_terminator, LineIndexFn &&get_line) {
    if (const auto valid = validate_newline_policy(policy, op); !valid) {
        return std::unexpected(valid.error());
    }
    if (count == 0) {
        return Text{};
    }
    std::size_t total_bytes = 0;
    for (std::size_t i = 0; i < count; ++i) {
        const std::string_view piece = get_content(i);
        if (const auto ok = add_checked(total_bytes, piece.size(), get_line(i), op); !ok) {
            return std::unexpected(ok.error());
        }
        if (i + 1 < count) {
            const std::string_view sep = join_separator(get_terminator(i), policy);
            if (const auto ok = add_checked(total_bytes, sep.size(), get_line(i), op); !ok) {
                return std::unexpected(ok.error());
            }
        }
    }
    std::string joined;
    joined.reserve(total_bytes);
    for (std::size_t i = 0; i < count; ++i) {
        joined.append(get_content(i));
        if (i + 1 < count) {
            joined.append(join_separator(get_terminator(i), policy));
        }
    }
    auto owned = Text::from_utf8(std::string_view(joined));
    if (!owned) {
        return std::unexpected(make_error(
            TextLineSelectionErrorCode::invalid_utf8_boundary, op,
            owned.error().byte_offset(), 0));
    }
    return *std::move(owned);
}

} // namespace

Result<TextLineSelection, TextLineSelectionError>
TextLineSelection::select_lines(const TextLineMap &map, LineIndexRange lines) {
    constexpr auto op = TextLineSelectionOperation::line_selection;
    const auto valid = validate_line_index_range(map, lines, op);
    if (!valid) {
        return std::unexpected(valid.error());
    }
    std::vector<SelectedLine> selected;
    selected.reserve(valid->count());
    for (std::size_t line = valid->begin_line; line < valid->end_line; ++line) {
        auto entry = build_selected_line(map, line, op);
        if (!entry) {
            return std::unexpected(entry.error());
        }
        selected.push_back(std::move(*entry));
    }
    return TextLineSelection(std::move(selected));
}

Result<TextLineSelection, TextLineSelectionError>
TextLineSelection::select_lines(const TextLineMap &map,
                                std::span<const std::size_t> line_indices) {
    constexpr auto op = TextLineSelectionOperation::line_selection;
    std::vector<SelectedLine> selected;
    selected.reserve(line_indices.size());
    for (const std::size_t line : line_indices) {
        auto entry = build_selected_line(map, line, op);
        if (!entry) {
            return std::unexpected(entry.error());
        }
        selected.push_back(std::move(*entry));
    }
    return TextLineSelection(std::move(selected));
}

Result<TextLineSelection, TextLineSelectionError>
TextLineSelection::select_for_byte_range(const TextLineMap &map, TextByteRange range,
                                         LineRangePolicy policy) {
    constexpr auto op = TextLineSelectionOperation::line_selection;
    if (const auto valid = validate_line_range_policy(policy, op); !valid) {
        return std::unexpected(valid.error());
    }
    const auto positions = resolve_byte_pair(map, range, op);
    if (!positions) {
        return std::unexpected(positions.error());
    }
    return select_lines(map, line_range_from_positions(positions->start, positions->end, policy));
}

Result<TextLineSelection, TextLineSelectionError>
TextLineSelection::select_for_source_range(const TextLineMap &map, TextSourceRange range,
                                           LineRangePolicy policy) {
    constexpr auto op = TextLineSelectionOperation::line_selection;
    if (const auto valid = validate_line_range_policy(policy, op); !valid) {
        return std::unexpected(valid.error());
    }
    const auto bytes = resolve_position_pair(map, range, op);
    if (!bytes) {
        return std::unexpected(bytes.error());
    }
    return select_lines(map, line_range_from_positions(range.start, range.end, policy));
}

Result<SelectedLine, TextLineSelectionError>
TextLineSelection::line_at(std::size_t index) const {
    if (index >= lines_.size()) {
        return std::unexpected(make_error(
            TextLineSelectionErrorCode::line_out_of_range,
            TextLineSelectionOperation::line_selection, index, index));
    }
    return lines_[index];
}

Result<Text, TextLineSelectionError> TextLineSelection::join(NewlinePolicy policy) const {
    return join_lines(lines_, policy);
}

Result<TextSourceRange, TextLineSelectionError>
resolve_source_range(const TextLineMap &map, TextByteRange range) {
    return resolve_byte_pair(map, range, TextLineSelectionOperation::byte_to_position);
}

Result<TextByteRange, TextLineSelectionError>
resolve_byte_range(const TextLineMap &map, TextSourceRange range) {
    return resolve_position_pair(map, range, TextLineSelectionOperation::position_to_byte);
}

Result<ExtractedTextRange, TextLineSelectionError>
extract_range(const TextLineMap &map, TextByteRange range) {
    constexpr auto op = TextLineSelectionOperation::range_extraction;
    const auto positions = resolve_byte_pair(map, range, op);
    if (!positions) {
        return std::unexpected(positions.error());
    }
    auto owned = map.range_text(range.begin, range.end);
    if (!owned) {
        return std::unexpected(make_error(
            TextLineSelectionErrorCode::invalid_utf8_boundary, op,
            owned.error().offset(), positions->start.line));
    }
    return ExtractedTextRange{
        .bytes = range,
        .positions = *positions,
        .text = std::move(*owned),
    };
}

Result<ExtractedTextRange, TextLineSelectionError>
extract_range(const TextLineMap &map, TextSourceRange range) {
    constexpr auto op = TextLineSelectionOperation::range_extraction;
    const auto bytes = resolve_position_pair(map, range, op);
    if (!bytes) {
        return std::unexpected(bytes.error());
    }
    auto owned = map.range_text(bytes->begin, bytes->end);
    if (!owned) {
        return std::unexpected(make_error(
            TextLineSelectionErrorCode::invalid_utf8_boundary, op,
            owned.error().offset(), range.start.line));
    }
    return ExtractedTextRange{
        .bytes = *bytes,
        .positions = range,
        .text = std::move(*owned),
    };
}

Result<Text, TextLineSelectionError>
extract_text(const TextLineMap &map, TextByteRange range) {
    auto extracted = extract_range(map, range);
    if (!extracted) {
        return std::unexpected(extracted.error());
    }
    return std::move(extracted->text);
}

Result<Text, TextLineSelectionError>
extract_text(const TextLineMap &map, TextSourceRange range) {
    auto extracted = extract_range(map, range);
    if (!extracted) {
        return std::unexpected(extracted.error());
    }
    return std::move(extracted->text);
}

Result<Text, TextLineSelectionError>
join_lines(const TextLineMap &map, LineIndexRange lines, NewlinePolicy policy) {
    constexpr auto op = TextLineSelectionOperation::join_lines;
    if (const auto valid_policy = validate_newline_policy(policy, op); !valid_policy) {
        return std::unexpected(valid_policy.error());
    }
    const auto valid_lines = validate_line_index_range(map, lines, op);
    if (!valid_lines) {
        return std::unexpected(valid_lines.error());
    }
    std::vector<InspectedLine> inspected;
    inspected.reserve(valid_lines->count());
    for (std::size_t line = valid_lines->begin_line; line < valid_lines->end_line; ++line) {
        auto info = inspect_line(map, line, op);
        if (!info) {
            return std::unexpected(info.error());
        }
        inspected.push_back(*info);
    }
    return join_sequence(
        inspected.size(), policy, op,
        [&](std::size_t i) -> std::string_view { return inspected[i].content.utf8(); },
        [&](std::size_t i) -> LineTerminator { return inspected[i].terminator; },
        [&](std::size_t i) -> std::size_t { return inspected[i].line; });
}

Result<Text, TextLineSelectionError>
join_lines(const TextLineMap &map, std::span<const std::size_t> line_indices,
           NewlinePolicy policy) {
    constexpr auto op = TextLineSelectionOperation::join_lines;
    if (const auto valid_policy = validate_newline_policy(policy, op); !valid_policy) {
        return std::unexpected(valid_policy.error());
    }
    std::vector<InspectedLine> inspected;
    inspected.reserve(line_indices.size());
    for (const std::size_t line : line_indices) {
        auto info = inspect_line(map, line, op);
        if (!info) {
            return std::unexpected(info.error());
        }
        inspected.push_back(*info);
    }
    return join_sequence(
        inspected.size(), policy, op,
        [&](std::size_t i) -> std::string_view { return inspected[i].content.utf8(); },
        [&](std::size_t i) -> LineTerminator { return inspected[i].terminator; },
        [&](std::size_t i) -> std::size_t { return inspected[i].line; });
}

Result<Text, TextLineSelectionError>
join_lines(std::span<const SelectedLine> lines, NewlinePolicy policy) {
    constexpr auto op = TextLineSelectionOperation::join_lines;
    return join_sequence(
        lines.size(), policy, op,
        [&](std::size_t i) -> std::string_view { return lines[i].text.utf8(); },
        [&](std::size_t i) -> LineTerminator { return lines[i].terminator; },
        [&](std::size_t i) -> std::size_t { return lines[i].line; });
}

} // namespace cx
