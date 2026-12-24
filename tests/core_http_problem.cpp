// SPDX-License-Identifier: Apache-2.0
#include <cx/http/problem.hpp>

#include <cstdlib>
#include <iostream>
#include <string>
#include <string_view>

namespace {

void check(bool condition, std::string_view message) {
    if (!condition) {
        std::cerr << "FAIL: " << message << '\n';
        std::exit(EXIT_FAILURE);
    }
}

std::string body_text(const cx::http::Response& response) {
    std::string result;
    result.reserve(response.body.size());
    for (std::byte byte : response.body) {
        result.push_back(static_cast<char>(std::to_integer<unsigned char>(byte)));
    }
    return result;
}

void test_required_defaults_and_response() {
    using namespace cx::http;
    Problem problem;
    check(problem.type == "about:blank", "Problem type defaults to about:blank");
    check(problem.status == 500, "Problem status defaults to 500");
    check(problem.title.empty() && problem.detail.empty() && problem.instance.empty(),
          "optional text fields default empty");
    check(problem.errors.empty(), "errors default empty");

    auto response = build_problem_response(problem);
    check(response.has_value(), "default Problem builds a response");
    check(response->status == 500, "response preserves status");
    check(response->headers.first("Content-Type").value_or("") == kProblemMediaType,
          "response uses problem JSON content type");
    const auto text = body_text(*response);
    check(text == "{\"type\":\"about:blank\",\"title\":\"Internal Server Error\",\"status\":500}",
          "default fields serialize with default reason title");
    check(response->headers.first("Content-Length").value_or("") == std::to_string(text.size()),
          "response content length matches body bytes");
}

void test_json_fields_and_escaping() {
    using namespace cx::http;
    ProblemBuilder builder(422, "Invalid \"record\"", "https://example.test/problems/invalid");
    builder.detail("line one\nline two\\end")
        .instance("/requests/7")
        .add_error("profile.name", "required", "Name\tmissing");
    auto json = builder.build_json();
    check(json.has_value(), "explicit problem fields serialize");
    check(json->find("\\\"record\\\"") != std::string::npos, "quotes are escaped");
    check(json->find("line one\\nline two\\\\end") != std::string::npos,
          "newline and backslash are escaped");
    check(json->find("Name\\tmissing") != std::string::npos, "field error controls are escaped");
    check(json->find("\"errors\":[{\"path\":\"profile.name\",\"code\":\"required\",\"message\":\"Name\\tmissing\"}]") != std::string::npos,
          "field errors are serialized as structured extension details");
    check(json->find("\"instance\":\"/requests/7\"") != std::string::npos,
          "instance is serialized");

    Problem custom;
    custom.type = "https://example.test/problem/custom";
    custom.status = 400;
    auto custom_json = serialize_problem_json(custom);
    check(custom_json && custom_json->find("\"title\"") == std::string::npos,
          "custom type does not invent a title");
}

void test_invalid_shapes_and_limits() {
    using namespace cx::http;
    Problem invalid;
    invalid.status = 99;
    auto bad_status = serialize_problem_json(invalid);
    check(!bad_status && bad_status.error().code == ProblemErrorCode::invalid_status &&
              bad_status.error().field == "status",
          "out-of-range status returns structured status error");

    ProblemSerializeOptions require_error;
    require_error.require_error_status = true;
    invalid.status = 200;
    auto non_error = serialize_problem_json(invalid, require_error);
    check(!non_error && non_error.error().code == ProblemErrorCode::invalid_status,
          "error status requirement is enforced");

    ProblemResponseOptions response_options;
    invalid.status = 204;
    auto bodyless = build_problem_response(invalid, response_options);
    check(!bodyless && bodyless.error().code == ProblemErrorCode::invalid_status,
          "bodyless status cannot produce a Problem response");

    Problem malformed;
    malformed.detail = std::string("secret\xFF", 7);
    auto bad_utf8 = serialize_problem_json(malformed);
    check(!bad_utf8 && bad_utf8.error().code == ProblemErrorCode::invalid_utf8 &&
              bad_utf8.error().field == "detail",
          "invalid UTF-8 returns field-specific error without rendering raw input");
    check(bad_utf8.error().field.find("secret") == std::string::npos,
          "error metadata excludes private raw input");

    Problem too_many;
    too_many.errors.push_back({"x", "bad", "invalid"});
    ProblemSerializeOptions count_limit;
    count_limit.max_errors = 0;
    auto count_error = serialize_problem_json(too_many, count_limit);
    check(!count_error && count_error.error().code == ProblemErrorCode::too_many_errors,
          "error count limit is enforced");

    ProblemSerializeOptions field_limit;
    field_limit.max_field_bytes = 3;
    too_many.errors.clear();
    too_many.title = "long";
    auto field_error = serialize_problem_json(too_many, field_limit);
    check(!field_error && field_error.error().code == ProblemErrorCode::output_too_large &&
              field_error.error().field == "title",
          "field byte limit returns structured field error");

    ProblemSerializeOptions byte_limit;
    byte_limit.max_bytes = 8;
    auto output_error = serialize_problem_json(Problem{}, byte_limit);
    check(!output_error && output_error.error().code == ProblemErrorCode::output_too_large,
          "maximum output byte limit is enforced");
}

void test_builder_response_validation_and_extensions() {
    using namespace cx::http;
    auto response = ProblemBuilder(404).header("X-Request-Id", "req-9").build_response();
    check(response.has_value(), "builder creates response with additional header");
    check(response->headers.first("X-Request-Id").value_or("") == "req-9",
          "caller supplied extension header is retained");
    check(response->reason == "Not Found", "known status gets standard reason phrase");

    auto conflict = ProblemBuilder(400).header("content-length", "999").build_response();
    check(!conflict && conflict.error().code == ProblemErrorCode::invalid_header_input &&
              conflict.error().field == "extra_headers",
          "reserved framing header is rejected");

    auto bad_reason = ProblemBuilder(400).reason("bad\rreason").build_response();
    check(!bad_reason && bad_reason.error().code == ProblemErrorCode::invalid_header_input &&
              bad_reason.error().field == "reason",
          "invalid reason phrase is rejected");
}

} // namespace

int main() {
    test_required_defaults_and_response();
    test_json_fields_and_escaping();
    test_invalid_shapes_and_limits();
    test_builder_response_validation_and_extensions();
    return EXIT_SUCCESS;
}
