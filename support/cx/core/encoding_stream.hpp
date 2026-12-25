#pragma once
// SPDX-License-Identifier: Apache-2.0
#include "encoding.hpp"

#include <array>
#include <cstddef>
#include <optional>
#include <span>
#include <string>
#include <string_view>
#include <utility>
#include <vector>

namespace cx {

// Each successful update returns the output produced by that call. Append it
// to the caller's output. finalize() returns any remaining output. A failure
// is terminal and subsequent calls return the same error. Output from earlier
// successful calls remains valid. Offsets count input bytes from the start of
// the stream. Output limits count bytes across all calls.
class Base64Encoder {
    Base64Alphabet alphabet_;
    Base64Padding padding_;
    std::size_t limit_;
    std::size_t input_ = 0;
    std::size_t output_ = 0;
    std::array<unsigned, 3> pending_{};
    std::size_t count_ = 0;
    bool finished_ = false;
    std::optional<EncodingError> error_;

    [[nodiscard]] std::unexpected<EncodingError> fail(EncodingErrorKind kind,
                                                       std::size_t offset) {
        error_.emplace(kind, offset);
        return std::unexpected(*error_);
    }

    void emit(std::string &out) const {
        const auto chars = encoding_detail::alphabet(alphabet_);
        const unsigned a = pending_[0];
        const unsigned b = count_ > 1 ? pending_[1] : 0;
        const unsigned c = count_ > 2 ? pending_[2] : 0;
        out.push_back(chars[a >> 2]);
        out.push_back(chars[((a & 3u) << 4) | (b >> 4)]);
        if (count_ > 1) out.push_back(chars[((b & 15u) << 2) | (c >> 6)]);
        else if (padding_ != Base64Padding::forbidden) out.push_back('=');
        if (count_ > 2) out.push_back(chars[c & 63u]);
        else if (padding_ != Base64Padding::forbidden) out.push_back('=');
    }

    [[nodiscard]] std::optional<EncodingErrorKind> room(std::size_t n,
                                                        std::size_t local,
                                                        std::size_t capacity) const {
        if (n > limit_ - output_ - local) return EncodingErrorKind::output_limit;
        if (n > capacity - local) return EncodingErrorKind::size_overflow;
        return std::nullopt;
    }

  public:
    explicit Base64Encoder(Base64Alphabet alphabet = Base64Alphabet::standard,
                           Base64Padding padding = Base64Padding::required,
                           std::size_t max_output = encoding_detail::unlimited) noexcept
        : alphabet_(alphabet), padding_(padding), limit_(max_output) {}

    [[nodiscard]] Result<Text, EncodingError> update(Bytes input) {
        if (error_) return std::unexpected(*error_);
        if (finished_) return fail(EncodingErrorKind::invalid_length, input_);
        if (input.size() > encoding_detail::unlimited - input_)
            return fail(EncodingErrorKind::size_overflow, input_);
        std::string out;
        for (std::byte byte : input) {
            pending_[count_++] = std::to_integer<unsigned char>(byte);
            ++input_;
            if (count_ == 3) {
                if (auto e = room(4, out.size(), out.max_size())) return fail(*e, 0);
                emit(out);
                count_ = 0;
            }
        }
        output_ += out.size();
        auto result = encoding_detail::ascii_text(std::move(out));
        if (!result) return fail(result.error().kind(), result.error().byte_offset());
        return result;
    }

    [[nodiscard]] Result<Text, EncodingError> update(const Buffer &input) {
        return update(input.bytes());
    }

    [[nodiscard]] Result<Text, EncodingError> finalize() {
        if (error_) return std::unexpected(*error_);
        if (finished_) return fail(EncodingErrorKind::invalid_length, input_);
        std::string out;
        if (count_ != 0) {
            const std::size_t n = padding_ == Base64Padding::forbidden ? count_ + 1 : 4;
            if (auto e = room(n, 0, out.max_size())) return fail(*e, 0);
            emit(out);
            output_ += n;
            count_ = 0;
        }
        finished_ = true;
        auto result = encoding_detail::ascii_text(std::move(out));
        if (!result) return fail(result.error().kind(), result.error().byte_offset());
        return result;
    }
};

// Decoding accepts ASCII base64 bytes in string_view chunks. TextView is also
// supported. Whitespace is rejected. A padded final quartet is checked before
// its bytes are returned. Optional padding accepts complete padding or none.
class Base64Decoder {
    Base64Alphabet alphabet_;
    Base64Padding padding_;
    std::size_t limit_;
    std::size_t input_ = 0;
    std::size_t output_ = 0;
    std::array<unsigned, 4> pending_{};
    std::size_t count_ = 0;
    std::size_t padding_left_ = 0;
    bool padding_started_ = false;
    bool finished_ = false;
    std::optional<EncodingError> error_;

    [[nodiscard]] std::unexpected<EncodingError> fail(EncodingErrorKind kind,
                                                       std::size_t offset) {
        error_.emplace(kind, offset);
        return std::unexpected(*error_);
    }

    [[nodiscard]] bool canonical() const noexcept {
        if (count_ == 2) return (pending_[1] & 15u) == 0;
        if (count_ == 3) return (pending_[2] & 3u) == 0;
        return true;
    }

    // count_ contains 2, 3, or 4 sextets. The caller checks canonical bits
    // for partial groups before emitting.
    [[nodiscard]] Result<void, EncodingError> emit(std::vector<std::byte> &out) {
        const std::size_t n = count_ - 1;
        if (n > limit_ - output_ - out.size())
            return fail(EncodingErrorKind::output_limit, 0);
        if (n > out.max_size() - out.size())
            return fail(EncodingErrorKind::size_overflow, 0);
        out.push_back(static_cast<std::byte>((pending_[0] << 2) | (pending_[1] >> 4)));
        if (count_ > 2)
            out.push_back(static_cast<std::byte>(((pending_[1] & 15u) << 4) | (pending_[2] >> 2)));
        if (count_ > 3)
            out.push_back(static_cast<std::byte>(((pending_[2] & 3u) << 6) | pending_[3]));
        count_ = 0;
        return {};
    }

  public:
    explicit Base64Decoder(Base64Alphabet alphabet = Base64Alphabet::standard,
                           Base64Padding padding = Base64Padding::required,
                           std::size_t max_output = encoding_detail::unlimited) noexcept
        : alphabet_(alphabet), padding_(padding), limit_(max_output) {}

    [[nodiscard]] Result<Buffer, EncodingError> update(std::string_view input) {
        if (error_) return std::unexpected(*error_);
        if (finished_) return fail(EncodingErrorKind::invalid_length, input_);
        if (input.size() > encoding_detail::unlimited - input_)
            return fail(EncodingErrorKind::size_overflow, input_);
        std::vector<std::byte> out;
        for (char c : input) {
            const std::size_t offset = input_++;
            if (padding_started_) {
                if (padding_left_ == 0 || c != '=')
                    return fail(EncodingErrorKind::invalid_padding, offset);
                --padding_left_;
                if (padding_left_ == 0) {
                    auto step = emit(out);
                    if (!step) return std::unexpected(step.error());
                }
                continue;
            }
            if (c == '=') {
                if (padding_ == Base64Padding::forbidden || count_ < 2)
                    return fail(EncodingErrorKind::invalid_padding, offset);
                if (!canonical()) return fail(EncodingErrorKind::noncanonical_bits, offset - 1);
                padding_started_ = true;
                padding_left_ = 4 - count_ - 1;
                if (padding_left_ == 0) {
                    auto step = emit(out);
                    if (!step) return std::unexpected(step.error());
                }
                continue;
            }
            const int value = encoding_detail::base64_value(c, alphabet_);
            if (value < 0) return fail(EncodingErrorKind::invalid_character, offset);
            pending_[count_++] = static_cast<unsigned>(value);
            if (count_ == 4) {
                auto step = emit(out);
                if (!step) return std::unexpected(step.error());
            }
        }
        output_ += out.size();
        return Buffer::copy(Bytes(out.data(), out.size()));
    }

    [[nodiscard]] Result<Buffer, EncodingError> update(TextView input) {
        return update(input.utf8());
    }

    [[nodiscard]] Result<Buffer, EncodingError> finalize() {
        if (error_) return std::unexpected(*error_);
        if (finished_) return fail(EncodingErrorKind::invalid_length, input_);
        if (padding_left_ != 0) return fail(EncodingErrorKind::invalid_padding, input_);
        std::vector<std::byte> out;
        if (count_ != 0) {
            if (count_ == 1) return fail(EncodingErrorKind::invalid_length, input_);
            if (padding_ == Base64Padding::required)
                return fail(EncodingErrorKind::invalid_padding, input_);
            if (!canonical()) return fail(EncodingErrorKind::noncanonical_bits, input_ - 1);
            auto step = emit(out);
            if (!step) return std::unexpected(step.error());
        }
        output_ += out.size();
        finished_ = true;
        return Buffer::copy(Bytes(out.data(), out.size()));
    }
};

// Hex output is emitted by update; decoding retains a single high nibble.
class HexEncoder {
    HexCase case_;
    std::size_t limit_, input_{}, output_{};
    bool finished_{};
    std::optional<EncodingError> error_;
    std::unexpected<EncodingError> fail(EncodingErrorKind kind, std::size_t offset) {
        error_.emplace(kind, offset);
        return std::unexpected(*error_);
    }
  public:
    explicit HexEncoder(HexCase letter_case = HexCase::lower,
                        std::size_t max_output = encoding_detail::unlimited) noexcept
        : case_(letter_case), limit_(max_output) {}
    [[nodiscard]] Result<Text, EncodingError> update(Bytes input) {
        if (error_) return std::unexpected(*error_);
        if (finished_) return fail(EncodingErrorKind::invalid_length, input_);
        if (input.size() > encoding_detail::unlimited - input_)
            return fail(EncodingErrorKind::size_overflow, input_);
        auto result = hex_encode(input, case_, limit_ - output_);
        if (!result) return fail(result.error().kind(), result.error().byte_offset());
        input_ += input.size();
        output_ += input.size() * 2;
        return result;
    }
    [[nodiscard]] Result<Text, EncodingError> update(const Buffer &input) { return update(input.bytes()); }
    [[nodiscard]] Result<Text, EncodingError> finalize() {
        if (error_) return std::unexpected(*error_);
        if (finished_) return fail(EncodingErrorKind::invalid_length, input_);
        finished_ = true;
        return encoding_detail::ascii_text({});
    }
};
class HexDecoder {
    std::size_t limit_, input_{}, output_{};
    int high_ = -1;
    bool finished_{};
    std::optional<EncodingError> error_;
    std::unexpected<EncodingError> fail(EncodingErrorKind kind, std::size_t offset) {
        error_.emplace(kind, offset);
        return std::unexpected(*error_);
    }
  public:
    explicit HexDecoder(std::size_t max_output = encoding_detail::unlimited) noexcept
        : limit_(max_output) {}
    [[nodiscard]] Result<Buffer, EncodingError> update(std::string_view input) {
        if (error_) return std::unexpected(*error_);
        if (finished_) return fail(EncodingErrorKind::invalid_length, input_);
        if (input.size() > encoding_detail::unlimited - input_)
            return fail(EncodingErrorKind::size_overflow, input_);
        std::vector<std::byte> out;
        for (char c : input) {
            const auto at = input_++;
            const int value = encoding_detail::hex_value(c);
            if (value < 0) return fail(EncodingErrorKind::invalid_character, at);
            if (high_ == -1) high_ = value;
            else {
                if (out.size() >= limit_ - output_) return fail(EncodingErrorKind::output_limit, 0);
                if (out.size() == out.max_size()) return fail(EncodingErrorKind::size_overflow, 0);
                out.push_back(static_cast<std::byte>((high_ << 4) | value));
                high_ = -1;
            }
        }
        output_ += out.size();
        return Buffer::copy(Bytes(out.data(), out.size()));
    }
    [[nodiscard]] Result<Buffer, EncodingError> update(TextView input) { return update(input.utf8()); }
    [[nodiscard]] Result<Buffer, EncodingError> finalize() {
        if (error_) return std::unexpected(*error_);
        if (finished_ || high_ != -1) return fail(EncodingErrorKind::invalid_length, input_);
        finished_ = true;
        return Buffer::copy(Bytes{});
    }
};

} // namespace cx
