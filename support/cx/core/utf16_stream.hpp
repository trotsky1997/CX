// SPDX-License-Identifier: Apache-2.0
#pragma once

#include "owned_text.hpp"

#include <cstddef>
#include <limits>
#include <optional>

namespace cx {

enum class Utf16ByteOrder { little_endian, big_endian };

enum class Utf16StreamErrorCode { invalid_sequence, truncated, output_limit, closed };

struct Utf16StreamError {
    Utf16StreamErrorCode code;
    std::size_t offset;
};

// Incrementally decodes UTF-16 bytes into owned UTF-8. Error offsets refer to
// byte positions in the complete input stream. Incomplete units and surrogate
// pairs are retained until another feed or finish().
class Utf16Stream {
    Utf16ByteOrder order_;
    std::size_t limit_;
    std::size_t offset_ = 0;
    std::size_t emitted_ = 0;
    unsigned char first_byte_ = 0;
    std::size_t first_byte_offset_ = 0;
    bool have_byte_ = false;
    char16_t high_surrogate_ = 0;
    std::size_t high_surrogate_offset_ = 0;
    bool have_high_surrogate_ = false;
    bool closed_ = false;
    std::optional<Utf16StreamError> error_;

    [[nodiscard]] Result<void, Utf16StreamError> append_scalar(std::string &out,
                                                               char32_t cp,
                                                               std::size_t at);
    [[nodiscard]] Result<void, Utf16StreamError> fail(Utf16StreamErrorCode code,
                                                      std::size_t at);

  public:
    explicit Utf16Stream(Utf16ByteOrder order,
                         std::size_t output_limit = std::numeric_limits<std::size_t>::max())
        : order_(order), limit_(output_limit) {}

    [[nodiscard]] Result<Text, Utf16StreamError> feed(Bytes bytes);
    [[nodiscard]] Result<void, Utf16StreamError> finish();
};

} // namespace cx
