// SPDX-License-Identifier: Apache-2.0
#include <cx/http/http2_response_length.hpp>

#include <algorithm>
#include <charconv>
#include <limits>
#include <string>

namespace cx::http {
namespace {

bool status_forbids_content_length(unsigned status) noexcept {
    return (status >= 100 && status < 200) || status == 204;
}

bool status_forbids_body(unsigned status) noexcept {
    return (status >= 100 && status < 200) || status == 204 ||
           status == 205 || status == 304;
}

std::expected<std::uint64_t, Http2ResponseLengthError>
parse_length(std::string_view value) {
    // HTTP field values may have surrounding optional whitespace.
    while (!value.empty() && (value.front() == ' ' || value.front() == '\t'))
        value.remove_prefix(1);
    while (!value.empty() && (value.back() == ' ' || value.back() == '\t'))
        value.remove_suffix(1);
    if (value.empty())
        return std::unexpected(Http2ResponseLengthError{
            Http2ResponseLengthErrorCode::invalid_content_length});

    std::uint64_t result = 0;
    const auto [end, error] = std::from_chars(value.data(), value.data() + value.size(), result);
    if (error != std::errc{} || end != value.data() + value.size())
        return std::unexpected(Http2ResponseLengthError{
            Http2ResponseLengthErrorCode::invalid_content_length});
    return result;
}

} // namespace

std::expected<Http2ResponseLength, Http2ResponseLengthError>
Http2ResponseLength::create(const Response& response, std::string_view request_method) {
    std::optional<std::uint64_t> declared;
    for (const auto& field : response.headers.entries()) {
        if (field.name.size() != 14 ||
            !std::equal(field.name.begin(), field.name.end(), "content-length",
                        [](char a, char b) {
                            if (a >= 'A' && a <= 'Z') a = static_cast<char>(a + ('a' - 'A'));
                            if (b >= 'A' && b <= 'Z') b = static_cast<char>(b + ('a' - 'A'));
                            return a == b;
                        }))
            continue;
        auto parsed = parse_length(field.value);
        if (!parsed) return std::unexpected(parsed.error());
        if (declared && *declared != *parsed)
            return std::unexpected(Http2ResponseLengthError{
                Http2ResponseLengthErrorCode::conflicting_content_length});
        declared = *parsed;
    }

    if (declared && status_forbids_content_length(response.status))
        return std::unexpected(Http2ResponseLengthError{
            Http2ResponseLengthErrorCode::forbidden_content_length});

    const bool head = request_method == "HEAD";
    const bool forbidden = head || status_forbids_body(response.status);
    if (forbidden && (!response.body.empty() || response.stream.has_value()))
        return std::unexpected(Http2ResponseLengthError{
            Http2ResponseLengthErrorCode::forbidden_body});

    Http2ResponseLength result{declared, forbidden};
    if (!forbidden && !response.stream) {
        auto accepted = result.accept_payload(response.body.size());
        if (!accepted) return std::unexpected(accepted.error());
    }
    return result;
}

std::expected<void, Http2ResponseLengthError>
Http2ResponseLength::accept_payload(std::size_t bytes) {
    if (body_forbidden_ && bytes != 0)
        return std::unexpected(Http2ResponseLengthError{
            Http2ResponseLengthErrorCode::forbidden_body});
    if (bytes > std::numeric_limits<std::uint64_t>::max() - accepted_)
        return std::unexpected(Http2ResponseLengthError{
            Http2ResponseLengthErrorCode::length_overflow});
    const auto prospective=accepted_+static_cast<std::uint64_t>(bytes);
    if (declared_ && prospective > *declared_)
        return std::unexpected(Http2ResponseLengthError{
            Http2ResponseLengthErrorCode::content_length_mismatch});
    accepted_=prospective;
    return {};
}

std::expected<void, Http2ResponseLengthError> Http2ResponseLength::finish() const {
    if (!body_forbidden_ && declared_ && accepted_ != *declared_)
        return std::unexpected(Http2ResponseLengthError{
            Http2ResponseLengthErrorCode::content_length_mismatch});
    return {};
}

} // namespace cx::http
