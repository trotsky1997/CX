#include "cx/http/form_data.hpp"

#include <cassert>
#include <cstddef>
#include <string_view>
#include <vector>

namespace {
using namespace cx::http;

std::vector<std::byte> bytes(std::string_view text) {
    std::vector<std::byte> result;
    result.reserve(text.size());
    for (unsigned char ch : text) {
        result.push_back(static_cast<std::byte>(ch));
    }
    return result;
}

std::string_view as_text(std::span<const std::byte> data) {
    return {reinterpret_cast<const char*>(data.data()), data.size()};
}

std::vector<std::byte> multipart_body() {
    return bytes(
        "--unit-boundary\r\n"
        "Content-Disposition: form-data; name=\"tag\"\r\n"
        "\r\n"
        "first\r\n"
        "--unit-boundary\r\n"
        "Content-Disposition: form-data; name=\"upload\"; filename=\"raw\\\\name.bin\"\r\n"
        "Content-Type: application/octet-stream\r\n"
        "\r\n"
        "A\0B\r\n"
        "--unit-boundary\r\n"
        "Content-Disposition: form-data; name=\"tag\"\r\n"
        "\r\n"
        "second\r\n"
        "--unit-boundary--\r\n");
}

void test_repeated_fields_file_metadata_and_owned_data() {
    auto body = multipart_body();
    // A string_view overload must copy its boundary and all parsed names, metadata and bytes.
    auto parsed = parse_form_data("multipart/form-data; boundary=unit-boundary", body);
    assert(parsed);
    body.clear();
    body.shrink_to_fit();

    const FormData& form = *parsed;
    assert(form.boundary() == "unit-boundary");
    assert(form.part_count() == 3);
    assert(form.field_count() == 2);
    assert(form.file_count() == 1);
    assert(form.total_payload_bytes() == 5 + 3 + 6);
    assert(form.contains("tag"));
    assert(!form.contains("absent"));

    const auto tags = form.values("tag");
    assert(tags.size() == 2);
    assert(tags[0].part_index == 0 && tags[1].part_index == 2);
    assert(tags[0].to_utf8() && *tags[0].to_utf8() == "first");
    assert(tags[1].to_utf8() && *tags[1].to_utf8() == "second");
    assert(form.text_values("tag") && form.text_values("tag")->size() == 2);
    auto duplicate = form.only("tag");
    assert(!duplicate && duplicate.error().code == FormDataErrorCode::duplicate_field);

    const FormDataEntry* upload = form.first("upload");
    assert(upload && upload->is_file());
    assert(upload->filename && *upload->filename == "raw\\name.bin");
    assert(upload->content_type);
    assert(upload->content_type->is("application", "octet-stream"));
    const std::vector<std::byte> expected{
        std::byte{'A'}, std::byte{0}, std::byte{'B'}};
    assert(upload->body == expected);
    assert(as_text(upload->bytes()).size() == expected.size());
    assert(form.files().size() == 1 && form.files("upload").size() == 1);

    const auto ordered = form.ordered_entries();
    assert(ordered.size() == 3);
    for (std::size_t i = 0; i < ordered.size(); ++i) {
        assert(form.entry_at_part(i) == ordered[i]);
    }
    assert(form.entry_at_part(3) == nullptr);
    assert(form.only_text("absent").error().code == FormDataErrorCode::missing_field);
}

void test_limits_and_invalid_boundary_or_part_header_values() {
    const auto body = multipart_body();
    const auto content_type = "multipart/form-data; boundary=unit-boundary";

    FormDataOptions options;
    options.max_parts = 2;
    auto too_many_parts = parse_form_data(content_type, body, options);
    assert(!too_many_parts);
    assert(too_many_parts.error().code == FormDataErrorCode::too_many_parts);

    options = {};
    options.max_values_per_field = 1;
    auto too_many_values = parse_form_data(content_type, body, options);
    assert(!too_many_values);
    assert(too_many_values.error().code == FormDataErrorCode::too_many_field_values);

    options = {};
    options.max_files = 0;
    auto too_many_files = parse_form_data(content_type, body, options);
    assert(!too_many_files);
    assert(too_many_files.error().code == FormDataErrorCode::too_many_files);

    options = {};
    options.max_file_bytes = 2;
    auto oversized_file = parse_form_data(content_type, body, options);
    assert(!oversized_file);
    assert(oversized_file.error().code == FormDataErrorCode::file_too_large);

    auto invalid_boundary = parse_form_data(
        "multipart/form-data; boundary=\"bad boundary\"", body);
    assert(!invalid_boundary);
    assert(invalid_boundary.error().code == FormDataErrorCode::invalid_boundary);

    const auto malformed_header_body = bytes(
        "--unit-boundary\r\n"
        "Content-Disposition: form-data; name=\"x\"\r\n"
        "X-Invalid: bad\001value\r\n"
        "\r\n"
        "v\r\n"
        "--unit-boundary--\r\n");
    auto invalid_header = parse_form_data(content_type, malformed_header_body);
    assert(!invalid_header);
    assert(invalid_header.error().code == FormDataErrorCode::invalid_header_value);
}
} // namespace

int main() {
    test_repeated_fields_file_metadata_and_owned_data();
    test_limits_and_invalid_boundary_or_part_header_values();
}
