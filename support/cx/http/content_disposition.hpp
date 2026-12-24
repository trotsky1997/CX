#pragma once
// SPDX-License-Identifier: Apache-2.0

#ifndef CX_HTTP_BUILDING_MODULE
#include "cx/core/prelude.hpp"
#include "cx/http/headers.hpp"
#include "cx/http/media.hpp"
#endif

#include <optional>
#include <string>
#include <string_view>

namespace cx::http {

// Parses the first Content-Disposition field in headers. Missing or repeated fields
// are reported as MediaError rather than silently choosing an ambiguous value.
[[nodiscard]] Result<ContentDisposition, MediaError> parse_content_disposition_header(
    const Headers& headers,
    ContentDispositionOptions options = {});

// Serializes a disposition using the media serializer's token and quoted-string
// escaping rules, then stores it as a validated Content-Disposition header.
[[nodiscard]] Result<void, MediaError> set_content_disposition_header(
    Headers& headers,
    const ContentDisposition& disposition,
    MediaFormatOptions options = {});

// Builds an attachment or inline disposition. ASCII filenames are emitted as
// filename=; non-ASCII UTF-8 filenames also receive an RFC 5987 filename*= value.
[[nodiscard]] Result<ContentDisposition, MediaError> make_content_disposition(
    bool attachment,
    std::optional<std::string_view> filename = std::nullopt,
    std::string_view language = {});

// Convenience formatter for the common attachment and inline cases.
[[nodiscard]] Result<std::string, MediaError> format_content_disposition(
    bool attachment,
    std::optional<std::string_view> filename = std::nullopt,
    std::string_view language = {},
    MediaFormatOptions options = {});

} // namespace cx::http
