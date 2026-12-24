// SPDX-License-Identifier: Apache-2.0
#include <cx/http/form_writer.hpp>

namespace cx::http {

FormWriter::FormWriter(FormOptions options) : options_(options) {}

Result<void, QueryError> FormWriter::append(TextView key, std::optional<TextView> value) {
    return form_.append(key, value);
}

Result<void, QueryError> FormWriter::append_utf8(
    std::string_view key, std::optional<std::string_view> value) {
    return form_.append_utf8(key, value);
}

void FormWriter::append_bytes(std::string_view key, std::optional<std::string_view> value) {
    form_.append_bytes(key, value);
}

std::size_t FormWriter::size() const noexcept { return form_.size(); }
bool FormWriter::empty() const noexcept { return form_.empty(); }
void FormWriter::clear() noexcept { form_.clear(); }

Result<std::string, FormError> FormWriter::encode() const {
    return form_.encode(options_);
}

Result<Text, FormError> FormWriter::encode_text() const {
    return form_.encode_text(options_);
}

Result<std::vector<std::byte>, FormError> FormWriter::encode_body() const {
    return form_.encode_body(options_);
}

Result<EncodedFormBody, FormError> FormWriter::encode_with_header() const {
    return encode_form_body_with_header(form_, options_);
}

} // namespace cx::http
