// SPDX-License-Identifier: Apache-2.0

#include "cx/http/content_disposition.hpp"

#include <cstddef>
#include <string>
#include <string_view>

namespace cx::http {
namespace {

MediaError error(MediaErrorCode code, std::size_t offset = 0) {
    return MediaError{code, offset};
}

bool is_ascii(std::string_view value) noexcept {
    for (unsigned char ch : value) {
        if (ch >= 0x80) return false;
    }
    return true;
}

} // namespace

Result<ContentDisposition, MediaError> parse_content_disposition_header(
    const Headers& headers,
    ContentDispositionOptions options) {
    const auto fields = headers.all("content-disposition");
    if (fields.empty()) return std::unexpected(error(MediaErrorCode::empty_input));
    if (fields.size() != 1) return std::unexpected(error(MediaErrorCode::duplicate_parameter));
    return ContentDisposition::parse(fields.front(), options);
}

Result<void, MediaError> set_content_disposition_header(
    Headers& headers,
    const ContentDisposition& disposition,
    MediaFormatOptions options) {
    auto serialized = disposition.serialize(options);
    if (!serialized) return std::unexpected(serialized.error());

    auto stored = headers.set("Content-Disposition", *serialized);
    if (!stored) {
        return std::unexpected(error(
            stored.error() == HeaderError::invalid_name || stored.error() == HeaderError::invalid_value
                ? MediaErrorCode::unserializable_value
                : MediaErrorCode::too_many_bytes));
    }
    return {};
}

Result<ContentDisposition, MediaError> make_content_disposition(
    bool attachment,
    std::optional<std::string_view> filename,
    std::string_view language) {
    auto made = ContentDisposition::make(attachment ? "attachment" : "inline");
    if (!made) return std::unexpected(made.error());

    if (!filename) return *made;

    if (is_ascii(*filename)) {
        auto added = made->set_filename(*filename);
        if (!added) return std::unexpected(added.error());
        return *made;
    }

    // Keep a conservative ASCII fallback for older recipients. Replacing each
    // non-ASCII byte avoids emitting invalid header text or pretending it is UTF-8.
    std::string fallback;
    fallback.reserve(filename->size());
    for (unsigned char ch : *filename) {
        fallback.push_back(ch < 0x80 ? static_cast<char>(ch) : '_');
    }
    auto plain = made->set_filename(fallback);
    if (!plain) return std::unexpected(plain.error());
    auto extended = made->set_ext_filename(*filename, language);
    if (!extended) return std::unexpected(extended.error());
    return *made;
}

Result<std::string, MediaError> format_content_disposition(
    bool attachment,
    std::optional<std::string_view> filename,
    std::string_view language,
    MediaFormatOptions options) {
    auto disposition = make_content_disposition(attachment, filename, language);
    if (!disposition) return std::unexpected(disposition.error());
    return disposition->serialize(options);
}

} // namespace cx::http
