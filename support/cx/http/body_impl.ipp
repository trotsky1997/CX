// SPDX-License-Identifier: Apache-2.0

namespace cx::http {
namespace {

enum class ChunkLineStatus { ok, malformed, overflow };

struct ChunkLineResult {
    ChunkLineStatus status = ChunkLineStatus::malformed;
    std::uint64_t size = 0;
};

constexpr bool is_bws(unsigned char c) noexcept {
    return c == ' ' || c == '\t';
}

constexpr bool is_tchar(unsigned char c) noexcept {
    if ((c >= '0' && c <= '9') || (c >= 'A' && c <= 'Z') || (c >= 'a' && c <= 'z')) {
        return true;
    }
    switch (c) {
    case '!':
    case '#':
    case '$':
    case '%':
    case '&':
    case '\'':
    case '*':
    case '+':
    case '-':
    case '.':
    case '^':
    case '_':
    case '`':
    case '|':
    case '~':
        return true;
    default:
        return false;
    }
}

constexpr int hex_digit(unsigned char c) noexcept {
    if (c >= '0' && c <= '9') {
        return c - '0';
    }
    if (c >= 'A' && c <= 'F') {
        return 10 + (c - 'A');
    }
    if (c >= 'a' && c <= 'f') {
        return 10 + (c - 'a');
    }
    return -1;
}

constexpr bool is_qdtext(unsigned char c) noexcept {
    return c == '\t' || c == ' ' || c == 0x21 || (c >= 0x23 && c <= 0x5B) ||
           (c >= 0x5D && c <= 0x7E) || c >= 0x80;
}

constexpr bool is_field_value_char(unsigned char c) noexcept {
    return c == '\t' || c == ' ' || (c >= 0x21 && c <= 0x7E) || c >= 0x80;
}

std::size_t skip_bws(std::string_view s, std::size_t pos) noexcept {
    while (pos < s.size() && is_bws(static_cast<unsigned char>(s[pos]))) {
        ++pos;
    }
    return pos;
}

bool parse_token(std::string_view s, std::size_t& pos) noexcept {
    const std::size_t start = pos;
    while (pos < s.size() && is_tchar(static_cast<unsigned char>(s[pos]))) {
        ++pos;
    }
    return pos > start;
}

bool parse_quoted_string(std::string_view s, std::size_t& pos) noexcept {
    if (pos >= s.size() || s[pos] != '"') {
        return false;
    }
    ++pos;
    while (pos < s.size()) {
        const unsigned char c = static_cast<unsigned char>(s[pos]);
        if (c == '"') {
            ++pos;
            return true;
        }
        if (c == '\\') {
            ++pos;
            if (pos >= s.size() || !is_field_value_char(static_cast<unsigned char>(s[pos]))) {
                return false;
            }
            ++pos;
            continue;
        }
        if (!is_qdtext(c)) {
            return false;
        }
        ++pos;
    }
    return false;
}

ChunkLineResult parse_chunk_size_line(std::string_view line) noexcept {
    std::size_t pos = 0;
    std::uint64_t size = 0;
    bool overflow = false;
    while (pos < line.size()) {
        const int digit = hex_digit(static_cast<unsigned char>(line[pos]));
        if (digit < 0) {
            break;
        }
        if (!overflow) {
            const auto d = static_cast<std::uint64_t>(digit);
            if (size > (std::numeric_limits<std::uint64_t>::max() - d) / 16u) {
                overflow = true;
            } else {
                size = size * 16u + d;
            }
        }
        ++pos;
    }
    if (pos == 0) {
        return {ChunkLineStatus::malformed, 0};
    }

    while (pos < line.size()) {
        pos = skip_bws(line, pos);
        if (pos >= line.size() || line[pos] != ';') {
            return {ChunkLineStatus::malformed, 0};
        }
        ++pos;
        pos = skip_bws(line, pos);
        if (!parse_token(line, pos)) {
            return {ChunkLineStatus::malformed, 0};
        }
        const std::size_t after_name = skip_bws(line, pos);
        if (after_name < line.size() && line[after_name] == '=') {
            pos = skip_bws(line, after_name + 1);
            if (pos >= line.size()) {
                return {ChunkLineStatus::malformed, 0};
            }
            if (line[pos] == '"') {
                if (!parse_quoted_string(line, pos)) {
                    return {ChunkLineStatus::malformed, 0};
                }
            } else {
                if (!parse_token(line, pos)) {
                    return {ChunkLineStatus::malformed, 0};
                }
            }
        } else if (after_name < line.size() && line[after_name] == ';') {
            pos = after_name;
        } else if (after_name == line.size() && after_name == pos) {
            pos = after_name;
        } else {
            return {ChunkLineStatus::malformed, 0};
        }
    }

    if (overflow) {
        return {ChunkLineStatus::overflow, 0};
    }
    return {ChunkLineStatus::ok, size};
}

bool is_valid_trailer_line(std::string_view line) noexcept {
    const std::size_t colon = line.find(':');
    if (colon == std::string_view::npos || colon == 0) {
        return false;
    }
    for (std::size_t i = 0; i < colon; ++i) {
        if (!is_tchar(static_cast<unsigned char>(line[i]))) {
            return false;
        }
    }
    for (std::size_t i = colon + 1; i < line.size(); ++i) {
        if (!is_field_value_char(static_cast<unsigned char>(line[i]))) {
            return false;
        }
    }
    return true;
}

} // namespace

BodyDecoder::BodyDecoder(BodyPlan plan, BodyOptions options)
    : plan_(plan), options_(options), state_(State::fixed) {
    switch (plan_.framing) {
    case Framing::none:
        if (plan_.length != 0) {
            state_ = State::failed;
            failure_ = BodyErrorCode::invalid_plan;
        } else {
            state_ = State::fixed;
            remaining_ = 0;
        }
        break;
    case Framing::content_length:
        if (plan_.length > static_cast<std::uint64_t>(options_.max_decoded_bytes)) {
            state_ = State::failed;
            failure_ = BodyErrorCode::decoded_limit;
        } else {
            state_ = State::fixed;
            remaining_ = plan_.length;
        }
        break;
    case Framing::chunked:
        if (plan_.length != 0) {
            state_ = State::failed;
            failure_ = BodyErrorCode::invalid_plan;
        } else {
            state_ = State::size_line;
        }
        break;
    case Framing::close_delimited:
        if (plan_.length != 0) {
            state_ = State::failed;
            failure_ = BodyErrorCode::invalid_plan;
        } else {
            state_ = State::close_delimited;
        }
        break;
    default:
        state_ = State::failed;
        failure_ = BodyErrorCode::invalid_plan;
        break;
    }
}

Result<BodyStep, BodyError> BodyDecoder::feed(Bytes input, bool eof) {
    if (state_ == State::failed) {
        const BodyErrorCode err = failure_;
        failure_ = BodyErrorCode::already_failed;
        return std::unexpected(BodyError{err});
    }
    if (state_ == State::taken) {
        return std::unexpected(BodyError{BodyErrorCode::already_failed});
    }
    if (state_ == State::complete) {
        state_ = State::failed;
        failure_ = BodyErrorCode::already_failed;
        return std::unexpected(BodyError{
            input.empty() ? BodyErrorCode::already_complete
                          : BodyErrorCode::bytes_after_message});
    }

    auto fail = [&](BodyErrorCode code) -> Result<BodyStep, BodyError> {
        state_ = State::failed;
        failure_ = BodyErrorCode::already_failed;
        return std::unexpected(BodyError{code});
    };

    std::size_t offset = 0;
    std::size_t produced = 0;
    bool need_more = false;

    auto append_decoded = [&](std::size_t count) -> bool {
        if (count > options_.max_decoded_bytes - decoded_bytes_) {
            return false;
        }
        const auto slice = input.subspan(offset, count);
        output_.insert(output_.end(), slice.begin(), slice.end());
        offset += count;
        produced += count;
        decoded_bytes_ += count;
        return true;
    };

    auto step_counted = [&](State next_state) -> std::optional<BodyErrorCode> {
        if (remaining_ == 0) {
            state_ = next_state;
            return std::nullopt;
        }
        const std::size_t avail = input.size() - offset;
        if (avail == 0) {
            need_more = true;
            return std::nullopt;
        }
        const std::size_t take = static_cast<std::size_t>(
            std::min<std::uint64_t>(remaining_, static_cast<std::uint64_t>(avail)));
        if (!append_decoded(take)) {
            return BodyErrorCode::decoded_limit;
        }
        remaining_ -= take;
        if (remaining_ == 0) {
            state_ = next_state;
        }
        return std::nullopt;
    };

    while (state_ != State::complete && !need_more) {
        switch (state_) {
        case State::fixed:
            if (const auto err = step_counted(State::complete)) {
                return fail(*err);
            }
            break;
        case State::close_delimited: {
            const std::size_t avail = input.size() - offset;
            if (avail > 0 && !append_decoded(avail)) {
                return fail(BodyErrorCode::decoded_limit);
            }
            if (eof) {
                state_ = State::complete;
            } else {
                need_more = true;
            }
            break;
        }
        case State::size_line: {
            if (offset >= input.size()) {
                need_more = true;
                break;
            }
            const char ch = static_cast<char>(
                std::to_integer<unsigned char>(input[offset]));
            if (line_bytes_ >= options_.max_chunk_line_bytes) {
                return fail(BodyErrorCode::malformed_chunk_size);
            }
            ++line_bytes_;
            ++offset;
            if (!line_.empty() && line_.back() == '\r') {
                if (ch != '\n') {
                    return fail(BodyErrorCode::malformed_chunk_size);
                }
                line_.pop_back();
                const ChunkLineResult parsed = parse_chunk_size_line(line_);
                line_.clear();
                line_bytes_ = 0;
                if (parsed.status == ChunkLineStatus::malformed) {
                    return fail(BodyErrorCode::malformed_chunk_size);
                }
                if (parsed.status == ChunkLineStatus::overflow) {
                    return fail(BodyErrorCode::chunk_size_overflow);
                }
                if (parsed.size == 0) {
                    state_ = State::trailer_line;
                } else {
                    const std::uint64_t headroom =
                        static_cast<std::uint64_t>(options_.max_decoded_bytes - decoded_bytes_);
                    if (parsed.size > headroom) {
                        return fail(BodyErrorCode::decoded_limit);
                    }
                    remaining_ = parsed.size;
                    state_ = State::data;
                }
                break;
            }
            if (ch == '\n') {
                return fail(BodyErrorCode::malformed_chunk_size);
            }
            line_.push_back(ch);
            break;
        }
        case State::data:
            if (const auto err = step_counted(State::data_cr)) {
                return fail(*err);
            }
            break;
        case State::data_cr:
            if (offset >= input.size()) {
                need_more = true;
                break;
            }
            if (input[offset] != std::byte{'\r'}) {
                return fail(BodyErrorCode::malformed_chunk_data);
            }
            ++offset;
            state_ = State::data_lf;
            break;
        case State::data_lf:
            if (offset >= input.size()) {
                need_more = true;
                break;
            }
            if (input[offset] != std::byte{'\n'}) {
                return fail(BodyErrorCode::malformed_chunk_data);
            }
            ++offset;
            state_ = State::size_line;
            line_.clear();
            line_bytes_ = 0;
            break;
        case State::trailer_line: {
            if (offset >= input.size()) {
                need_more = true;
                break;
            }
            const char ch = static_cast<char>(
                std::to_integer<unsigned char>(input[offset]));
            if (!line_.empty() && line_.back() == '\r') {
                if (ch != '\n') {
                    return fail(BodyErrorCode::malformed_trailer);
                }
                if (line_.size() == 1) {
                    ++offset;
                    line_.clear();
                    line_bytes_ = 0;
                    state_ = State::complete;
                    break;
                }
                if (trailer_bytes_ >= options_.max_trailer_bytes) {
                    return fail(BodyErrorCode::trailer_limit);
                }
                ++trailer_bytes_;
                ++offset;
                line_.pop_back();
                if (!is_valid_trailer_line(line_)) {
                    return fail(BodyErrorCode::malformed_trailer);
                }
                ++trailer_fields_;
                if (trailer_fields_ > options_.max_trailer_fields) {
                    return fail(BodyErrorCode::trailer_limit);
                }
                line_.clear();
                line_bytes_ = 0;
                break;
            }
            if (ch == '\n') {
                return fail(BodyErrorCode::malformed_trailer);
            }
            if (line_.empty() && ch == '\r') {
                ++offset;
                line_.push_back('\r');
                break;
            }
            if (trailer_bytes_ >= options_.max_trailer_bytes) {
                return fail(BodyErrorCode::trailer_limit);
            }
            ++trailer_bytes_;
            ++offset;
            line_.push_back(ch);
            break;
        }
        case State::complete:
        case State::failed:
        case State::taken:
            break;
        }
    }

    if (state_ != State::complete && eof) {
        return fail(BodyErrorCode::early_eof);
    }
    return BodyStep{
        .consumed = offset,
        .produced = produced,
        .complete = (state_ == State::complete),
    };
}

std::vector<std::byte> BodyDecoder::take_available() {
    return std::exchange(output_, {});
}

std::vector<std::byte> BodyDecoder::take_bytes() && {
    if (state_ != State::complete) {
        state_ = State::taken;
        failure_ = BodyErrorCode::already_failed;
        output_.clear();
        return {};
    }
    state_ = State::taken;
    failure_ = BodyErrorCode::already_failed;
    return std::exchange(output_, {});
}

Result<Text, BodyError> BodyDecoder::take_text() && {
    if (state_ == State::failed) {
        const BodyErrorCode err = failure_;
        state_ = State::taken;
        failure_ = BodyErrorCode::already_failed;
        output_.clear();
        return std::unexpected(BodyError{err});
    }
    if (state_ == State::taken) {
        return std::unexpected(BodyError{BodyErrorCode::already_failed});
    }
    if (state_ != State::complete) {
        state_ = State::taken;
        failure_ = BodyErrorCode::already_failed;
        output_.clear();
        return std::unexpected(BodyError{BodyErrorCode::early_eof});
    }
    state_ = State::taken;
    failure_ = BodyErrorCode::already_failed;
    auto bytes = std::exchange(output_, {});
    auto text = Text::from_utf8(Bytes{bytes});
    if (!text) {
        return std::unexpected(BodyError{BodyErrorCode::text_invalid});
    }
    return std::move(*text);
}

} // namespace cx::http
