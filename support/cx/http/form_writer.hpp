// SPDX-License-Identifier: Apache-2.0
#pragma once

#ifndef CX_HTTP_BUILDING_MODULE
#include <cx/core/prelude.hpp>
#include <cx/http/form.hpp>

#include <cstddef>
#include <string>
#include <string_view>
#include <vector>
#endif

namespace cx::http {

// Owns an ordered sequence of form fields. Appending preserves duplicate keys.
class FormWriter {
public:
    explicit FormWriter(FormOptions options = {});

    [[nodiscard]] Result<void, QueryError> append(
        TextView key, std::optional<TextView> value = std::nullopt);
    [[nodiscard]] Result<void, QueryError> append_utf8(
        std::string_view key, std::optional<std::string_view> value = std::nullopt);

    // Byte input follows Form::append_bytes semantics.
    void append_bytes(std::string_view key, std::optional<std::string_view> value = std::nullopt);

    [[nodiscard]] std::size_t size() const noexcept;
    [[nodiscard]] bool empty() const noexcept;
    void clear() noexcept;

    [[nodiscard]] Result<std::string, FormError> encode() const;
    [[nodiscard]] Result<Text, FormError> encode_text() const;
    [[nodiscard]] Result<std::vector<std::byte>, FormError> encode_body() const;
    [[nodiscard]] Result<EncodedFormBody, FormError> encode_with_header() const;

private:
    FormOptions options_;
    Form form_;
};

} // namespace cx::http
