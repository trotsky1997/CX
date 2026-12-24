// SPDX-License-Identifier: Apache-2.0
#include <cx/http/form.hpp>
#include <cx/http/form_data.hpp>
#include <cx/http/media.hpp>
#include <cx/http/multipart.hpp>
#include <cx/http/query.hpp>

#include <cassert>
#include <cstddef>
#include <string>
#include <string_view>
#include <vector>

using namespace cx::http;

namespace {

std::vector<std::byte> as_bytes(std::string_view value) {
    std::vector<std::byte> result;
    result.reserve(value.size());
    for (unsigned char c : value)
        result.push_back(static_cast<std::byte>(c));
    return result;
}

} // namespace

int main() {
    // Query preserves repeated keys, empty values, and bare keys distinctly.
    auto query_result = Query::parse_utf8("k=one&k=&flag&=empty-key&skip&&");
    assert(query_result);
    Query query = std::move(*query_result);
    assert(query.size() == 5);
    assert(query.count("k") == 2);
    assert(query.first_value("k") == std::optional<std::string_view>("one"));
    const auto values = query.all_values("k");
    assert(values.size() == 2 && values[1] == std::optional<std::string_view>(""));
    assert(query.find_first("flag") && !query.find_first("flag")->value);
    assert(query.contains("") && query.first_value("") == std::optional<std::string_view>("empty-key"));
    assert(query.remove("k") == 2 && query.count("k") == 0);

    QueryOptions query_options;
    query_options.plus_as_space = true;
    auto decoded = decode_component_bytes("a+b%2Bc%20d", query_options);
    assert(decoded && *decoded == "a b+c d");
    auto literal_plus = decode_component_bytes("a+b");
    assert(literal_plus && *literal_plus == "a+b");
    auto encoded = encode_component_bytes("a b+c");
    assert(encoded && *encoded == "a%20b%2Bc");
    assert(!decode_component_bytes("bad%2"));
    assert(!decode_component_bytes("bad%XZ"));

    constexpr std::string_view utf8 = "caf\xC3\xA9";
    auto utf8_encoded = encode_component_utf8(utf8);
    assert(utf8_encoded && utf8_encoded->utf8() == "caf%C3%A9");
    auto utf8_decoded = decode_component_utf8("caf%C3%A9");
    assert(utf8_decoded && utf8_decoded->utf8() == utf8);
    assert(!decode_component_utf8("%FF"));

    QueryOptions tiny_query;
    tiny_query.max_fields = 1;
    assert(!Query::parse_utf8("a=1&b=2", tiny_query));
    tiny_query = {};
    tiny_query.max_input_bytes = 2;
    assert(!Query::parse_utf8("abc", tiny_query));

    auto form_result = Form::parse_utf8("x=one+two&x=&bare");
    assert(form_result);
    Form form = std::move(*form_result);
    assert(form.count("x") == 2);
    assert(form.first_value("x") == std::optional<std::string_view>("one two"));
    auto form_wire = form.encode();
    assert(form_wire && *form_wire == "x=one%20two&x=&bare");
    auto body = encode_form_body_with_header(form);
    assert(body && body->content_type == kFormUrlEncodedContentType);
    auto form_roundtrip = Form::parse_body(body->body, body->content_type);
    assert(form_roundtrip && *form_roundtrip == form);
    assert(!validate_form_content_type(std::nullopt));
    assert(!validate_form_content_type("application/json"));
    assert(validate_form_content_type("application/x-www-form-urlencoded; charset=UTF-8"));
    FormOptions form_limits;
    form_limits.max_fields = 1;
    assert(!Form::parse_utf8("a=1&b=2", form_limits));

    // Multipart roundtrip and independently enforced limits.
    constexpr std::string_view boundary = "unit-test-boundary";
    assert(is_valid_boundary(boundary));
    assert(!is_valid_boundary("bad boundary"));
    auto extracted = extract_boundary("multipart/form-data; boundary=unit-test-boundary");
    assert(extracted && *extracted == boundary);
    assert(!extract_boundary("multipart/form-data"));

    Part part;
    assert(part.headers.append("Content-Disposition", "form-data; name=message"));
    part.body = as_bytes("hello");
    std::vector<Part> parts{part};
    auto multipart_wire = serialize_multipart(parts, boundary);
    assert(multipart_wire);
    auto multipart_parsed = parse_multipart(*multipart_wire, boundary);
    assert(multipart_parsed && multipart_parsed->size() == 1);
    assert((*multipart_parsed)[0].body == part.body);
    auto disposition = part_content_disposition((*multipart_parsed)[0]);
    assert(disposition && *disposition && (*disposition)->name == std::optional<std::string>("message"));

    MultipartOptions multipart_limits;
    multipart_limits.max_parts = 0;
    assert(!parse_multipart(*multipart_wire, boundary, multipart_limits));
    multipart_limits = {};
    multipart_limits.max_total_bytes = 1;
    assert(!parse_multipart(*multipart_wire, boundary, multipart_limits));
    assert(!parse_multipart(*multipart_wire, "bad boundary"));

    auto form_data = parse_form_data("multipart/form-data; boundary=unit-test-boundary", *multipart_wire);
    assert(form_data && form_data->part_count() == 1 && form_data->field_count() == 1);
    assert(form_data->only_text("message") && *form_data->only_text("message") == "hello");
    FormDataOptions data_limits;
    data_limits.max_parts = 0;
    assert(!parse_form_data("multipart/form-data; boundary=unit-test-boundary", *multipart_wire, data_limits));

    // Media type and disposition parse, normalize, and reject malformed input.
    auto media = MediaType::parse("Application/Problem+Json; charset=utf-8; profile=\"https://example.test/p\"");
    assert(media && media->is("application", "problem+json"));
    assert(media->essence() == "application/problem+json");
    assert(media->structured_syntax_suffix() == std::optional<std::string_view>("json"));
    assert(media->charset() == std::optional<std::string_view>("utf-8"));
    assert(!MediaType::parse("text/plain; charset=utf-8; charset=ascii"));
    MediaParseOptions keep_last;
    keep_last.duplicate_policy = DuplicateParameterPolicy::keep_last;
    auto duplicate_media = MediaType::parse("text/plain; charset=utf-8; charset=ascii", keep_last);
    assert(duplicate_media && duplicate_media->charset() == std::optional<std::string_view>("ascii"));
    assert(!MediaType::parse("text/plain; broken=\"unterminated"));

    auto cd = ContentDisposition::parse("attachment; filename=report.txt");
    assert(cd && cd->is_attachment() && cd->filename() == std::optional<std::string_view>("report.txt"));
    auto unicode_cd = ContentDisposition::parse("form-data; name=upload; filename*=UTF-8''caf%C3%A9.txt");
    assert(unicode_cd && unicode_cd->is_form_data());
    assert(unicode_cd->field_name() == std::optional<std::string_view>("upload"));
    assert(unicode_cd->ext_filename() == std::optional<std::string_view>("caf\xC3\xA9.txt"));
    assert(!ContentDisposition::parse("form-data; filename*=UTF-8''bad%Q0"));

    auto formatted = media->serialize();
    assert(formatted && formatted->find("application/problem+json") == 0);
    auto roundtrip_media = parse_media_type(*formatted);
    assert(roundtrip_media && roundtrip_media->is("application", "problem+json"));
    return 0;
}
