#pragma once
// SPDX-License-Identifier: Apache-2.0
#include "text_builder.hpp"
#include "unicode.hpp"

#include <cstddef>
#include <cstdint>
#include <optional>
#include <span>

namespace cx {

enum class TranscodeEncoding : std::uint8_t { utf8, utf16le, utf16be };

enum class TranscodeStreamErrorCode : std::uint8_t {
    invalid_encoding,
    output_limit,
    already_finished,
};

// offset is the byte offset in the complete input stream.
class TranscodeStreamError {
    TranscodeStreamErrorCode kind_;
    std::size_t offset_;

  public:
    constexpr TranscodeStreamError(TranscodeStreamErrorCode kind,
                                   std::size_t offset) noexcept
        : kind_(kind), offset_(offset) {}
    [[nodiscard]] constexpr TranscodeStreamErrorCode kind() const noexcept { return kind_; }
    [[nodiscard]] constexpr std::size_t offset() const noexcept { return offset_; }
    constexpr bool operator==(const TranscodeStreamError &) const noexcept = default;
};

// Incrementally decodes UTF-8 or UTF-16 into owned UTF-8 text. With no explicit
// encoding, a leading UTF-16 BOM selects byte order; otherwise UTF-8 is used.
// A BOM is consumed only at the beginning of the stream.
class TranscodeStream {
    TextBuilder builder_;
    const std::size_t max_bytes_;
    std::optional<TranscodeEncoding> requested_;
    TranscodeEncoding encoding_;
    bool encoding_selected_{};
    bool consume_bom_{};
    bool finished_{};
    bool failed_{};
    std::size_t input_offset_{};

    unsigned char probe_[3]{};
    std::size_t probe_size_{};
    unsigned char pending_[4]{};
    std::size_t pending_size_{};
    std::size_t pending_start_{};
    char16_t high_surrogate_{};
    std::size_t high_surrogate_start_{};
    bool have_high_surrogate_{};
    bool have_utf16_byte_{};
    unsigned char utf16_byte_{};
    std::size_t utf16_byte_offset_{};

    [[nodiscard]] Result<void, TranscodeStreamError> append_scalar(char32_t cp,
                                                                    std::size_t at) {
        auto result = builder_.append(cp);
        if (!result) {
            failed_ = true;
            return std::unexpected(TranscodeStreamError(TranscodeStreamErrorCode::output_limit, at));
        }
        return {};
    }

    [[nodiscard]] Result<void, TranscodeStreamError> select_encoding(bool end) {
        if (encoding_selected_) return {};
        if (!requested_) {
            if (probe_size_ >= 2 && probe_[0] == 0xFFu && probe_[1] == 0xFEu) {
                encoding_ = TranscodeEncoding::utf16le;
                for (std::size_t i = 2; i < probe_size_; ++i) {
                    pending_[pending_size_++] = probe_[i];
                }
                probe_size_ = 0;
            } else if (probe_size_ >= 2 && probe_[0] == 0xFEu && probe_[1] == 0xFFu) {
                encoding_ = TranscodeEncoding::utf16be;
                for (std::size_t i = 2; i < probe_size_; ++i) pending_[pending_size_++] = probe_[i];
                probe_size_ = 0;
            } else if (probe_size_ == 3 && probe_[0] == 0xEFu && probe_[1] == 0xBBu && probe_[2] == 0xBFu) {
                encoding_ = TranscodeEncoding::utf8;
                probe_size_ = 0;
            } else if (probe_size_ == 3 || end ||
                       (probe_size_ > 0 && probe_[0] != 0xEFu && probe_[0] != 0xFFu && probe_[0] != 0xFEu)) {
                encoding_ = TranscodeEncoding::utf8;
                for (std::size_t i = 0; i < probe_size_; ++i) pending_[pending_size_++] = probe_[i];
                probe_size_ = 0;
            } else {
                return {};
            }
        } else {
            encoding_ = *requested_;
            if (consume_bom_) {
                if (encoding_ == TranscodeEncoding::utf8 && probe_size_ == 3 &&
                    probe_[0] == 0xEFu && probe_[1] == 0xBBu && probe_[2] == 0xBFu) probe_size_ = 0;
                else if (encoding_ == TranscodeEncoding::utf16le && probe_size_ >= 2 &&
                         probe_[0] == 0xFFu && probe_[1] == 0xFEu) {
                    for (std::size_t i = 2; i < probe_size_; ++i) pending_[pending_size_++] = probe_[i];
                    probe_size_ = 0;
                } else if (encoding_ == TranscodeEncoding::utf16be && probe_size_ >= 2 &&
                           probe_[0] == 0xFEu && probe_[1] == 0xFFu) {
                    for (std::size_t i = 2; i < probe_size_; ++i) pending_[pending_size_++] = probe_[i];
                    probe_size_ = 0;
                } else {
                    for (std::size_t i = 0; i < probe_size_; ++i) pending_[pending_size_++] = probe_[i];
                    probe_size_ = 0;
                }
            } else {
                for (std::size_t i = 0; i < probe_size_; ++i) pending_[pending_size_++] = probe_[i];
                probe_size_ = 0;
            }
        }
        encoding_selected_ = true;
        return {};
    }

    [[nodiscard]] Result<void, TranscodeStreamError> process_byte(unsigned char byte,
                                                                  std::size_t at) {
        if (encoding_ == TranscodeEncoding::utf8) {
            if (pending_size_ == 0) {
                if (byte <= 0x7Fu) return append_scalar(static_cast<char32_t>(byte), at);
                if (byte >= 0xC2u && byte <= 0xDFu) pending_[0] = byte, pending_size_ = 1;
                else if (byte >= 0xE0u && byte <= 0xEFu) pending_[0] = byte, pending_size_ = 1;
                else if (byte >= 0xF0u && byte <= 0xF4u) pending_[0] = byte, pending_size_ = 1;
                else return std::unexpected(TranscodeStreamError(TranscodeStreamErrorCode::invalid_encoding, at));
                pending_start_ = at;
                return {};
            }
            const unsigned char lead = pending_[0];
            const std::size_t need = lead <= 0xDFu ? 2u : lead <= 0xEFu ? 3u : 4u;
            if ((byte & 0xC0u) != 0x80u ||
                (pending_size_ == 1 && ((lead == 0xE0u && byte < 0xA0u) ||
                 (lead == 0xEDu && byte > 0x9Fu) || (lead == 0xF0u && byte < 0x90u) ||
                 (lead == 0xF4u && byte > 0x8Fu))))
                return std::unexpected(TranscodeStreamError(TranscodeStreamErrorCode::invalid_encoding, at));
            pending_[pending_size_++] = byte;
            if (pending_size_ != need) return {};
            std::uint32_t cp = lead & (need == 2 ? 0x1Fu : need == 3 ? 0x0Fu : 0x07u);
            for (std::size_t i = 1; i < need; ++i) cp = (cp << 6u) | (pending_[i] & 0x3Fu);
            pending_size_ = 0;
            return append_scalar(static_cast<char32_t>(cp), pending_start_);
        }

        if (!have_utf16_byte_) {
            utf16_byte_ = byte;
            utf16_byte_offset_ = at;
            have_utf16_byte_ = true;
            return {};
        }
        have_utf16_byte_ = false;
        const std::uint16_t unit = encoding_ == TranscodeEncoding::utf16le
            ? static_cast<std::uint16_t>(utf16_byte_ | (static_cast<std::uint16_t>(byte) << 8u))
            : static_cast<std::uint16_t>((static_cast<std::uint16_t>(utf16_byte_) << 8u) | byte);
        if (have_high_surrogate_) {
            if (unit < 0xDC00u || unit > 0xDFFFu)
                return std::unexpected(TranscodeStreamError(TranscodeStreamErrorCode::invalid_encoding, at - 1));
            const std::uint32_t cp = 0x10000u + ((static_cast<std::uint32_t>(high_surrogate_) - 0xD800u) << 10u) + (unit - 0xDC00u);
            have_high_surrogate_ = false;
            return append_scalar(static_cast<char32_t>(cp), high_surrogate_start_);
        }
        if (unit >= 0xD800u && unit <= 0xDBFFu) {
            high_surrogate_ = static_cast<char16_t>(unit);
            high_surrogate_start_ = utf16_byte_offset_;
            have_high_surrogate_ = true;
            return {};
        }
        if (unit >= 0xDC00u && unit <= 0xDFFFu)
            return std::unexpected(TranscodeStreamError(TranscodeStreamErrorCode::invalid_encoding, utf16_byte_offset_));
        return append_scalar(static_cast<char32_t>(unit), utf16_byte_offset_);
    }

  public:
    explicit TranscodeStream(std::size_t max_output_bytes,
                             std::optional<TranscodeEncoding> encoding = std::nullopt,
                             bool consume_bom = true)
        : builder_(max_output_bytes), max_bytes_(max_output_bytes), requested_(encoding),
          encoding_(encoding.value_or(TranscodeEncoding::utf8)), consume_bom_(consume_bom) {}

    [[nodiscard]] Result<void, TranscodeStreamError> feed(std::span<const std::byte> bytes) {
        if (finished_ || failed_)
            return std::unexpected(TranscodeStreamError(TranscodeStreamErrorCode::already_finished, input_offset_));
        for (const std::byte raw : bytes) {
            const auto byte = std::to_integer<unsigned char>(raw);
            const std::size_t at = input_offset_++;
            if (!encoding_selected_) {
                if (probe_size_ < 3) probe_[probe_size_++] = byte;
                auto selected = select_encoding(false);
                if (!selected) return selected;
                if (!encoding_selected_) continue;
                for (std::size_t i = 0; i < pending_size_; ++i) {
                    auto result = process_byte(pending_[i], at - pending_size_ + i + 1);
                    if (!result) return result;
                }
                pending_size_ = 0;
                continue;
            }
            auto result = process_byte(byte, at);
            if (!result) return result;
        }
        return {};
    }

    [[nodiscard]] Result<Text, TranscodeStreamError> finish() {
        if (finished_ || failed_)
            return std::unexpected(TranscodeStreamError(TranscodeStreamErrorCode::already_finished, input_offset_));
        auto selected = select_encoding(true);
        if (!selected) return std::unexpected(selected.error());
        if (!encoding_selected_) encoding_selected_ = true, encoding_ = requested_.value_or(TranscodeEncoding::utf8);
        if (pending_size_ != 0 || have_utf16_byte_ || have_high_surrogate_) {
            failed_ = true;
            return std::unexpected(TranscodeStreamError(TranscodeStreamErrorCode::invalid_encoding,
                pending_size_ ? pending_start_ : have_utf16_byte_ ? utf16_byte_offset_ : high_surrogate_start_));
        }
        finished_ = true;
        auto text = builder_.finish();
        if (!text) return std::unexpected(TranscodeStreamError(TranscodeStreamErrorCode::output_limit, input_offset_));
        return std::move(*text);
    }

    void reset() {
        builder_ = TextBuilder(max_bytes_);
        encoding_ = requested_.value_or(TranscodeEncoding::utf8);
        encoding_selected_ = false; finished_ = false; failed_ = false; input_offset_ = 0;
        probe_size_ = pending_size_ = 0; have_high_surrogate_ = false; have_utf16_byte_ = false;
    }
};

} // namespace cx
