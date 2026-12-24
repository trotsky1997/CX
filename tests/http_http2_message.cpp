// SPDX-License-Identifier: Apache-2.0
#include <cx/http/http2_message.hpp>

#include <array>
#include <cstddef>
#include <cstdio>
#include <cstdlib>
#include <string>
#include <vector>

namespace {
using namespace cx::http;
using Code = Http2MessageErrorCode;
using Fields = std::vector<hpack::Field>;

void check(bool condition, const char* expression, int line) {
    if (!condition) {
        std::fprintf(stderr, "line %d: %s\n", line, expression);
        std::exit(1);
    }
}
#define CHECK(expr) check(static_cast<bool>(expr), #expr, __LINE__)

Fields base() {
    return {{":method", "GET"}, {":scheme", "https"},
            {":authority", "example.com"}, {":path", "/a?q=1"}};
}
void expect_request_error(const Fields& fields, Code code) {
    auto result = request_from_http2(fields);
    CHECK(!result);
    CHECK(result.error().code == code);
}
void add(Fields& fields, std::string name, std::string value) {
    fields.push_back({std::move(name), std::move(value)});
}
void test_request() {
    auto fields = base();
    fields[0].value = "POST";
    add(fields, "content-length", "3, 03");
    add(fields, "content-length", "3");
    add(fields, "te", "trailers");
    add(fields, "cookie", "a=1");
    add(fields, "cookie", "b=2");
    std::array<std::byte, 3> body{std::byte{1}, std::byte{2}, std::byte{3}};
    auto result = request_from_http2(fields, body);
    CHECK(result);
    CHECK(result->request.method == "POST");
    CHECK(result->request.target == "/a?q=1");
    CHECK(result->request.version == "HTTP/2.0");
    CHECK(result->scheme == "https");
    CHECK(result->authority == "example.com");
    CHECK(result->request.headers.first("host") == "example.com");
    CHECK(result->request.headers.all("cookie").size() == 2);
    CHECK(result->request.body.size() == 3);
    fields.clear();
    body[0] = std::byte{9};
    CHECK(result->request.body[0] == std::byte{1});
    CHECK(result->request.target == "/a?q=1");

    fields = base();
    fields.erase(fields.begin() + 2);
    add(fields, "host", "example.org:443");
    result = request_from_http2(fields);
    CHECK(result);
    CHECK(result->authority == "example.org:443");
    fields = base();
    add(fields, "host", "EXAMPLE.COM");
    CHECK(request_from_http2(fields));
    add(fields, "host", "example.com");
    expect_request_error(fields, Code::authority_mismatch);
    fields = base();
    add(fields, "host", "other.example");
    expect_request_error(fields, Code::authority_mismatch);
    fields = base();
    fields[0].value = "OPTIONS";
    fields[3].value = "*";
    CHECK(request_from_http2(fields));
    fields[0].value = "GET";
    expect_request_error(fields, Code::invalid_path);
}
void test_pseudo_headers() {
    auto fields = base();
    add(fields, ":path", "/second");
    expect_request_error(fields, Code::duplicate_pseudo_header);
    fields = base();
    add(fields, "accept", "*/*");
    add(fields, ":method", "GET");
    expect_request_error(fields, Code::pseudo_header_order);
    fields = base();
    add(fields, ":status", "200");
    expect_request_error(fields, Code::unknown_pseudo_header);
    fields = base();
    fields[0].value = "CONNECT";
    expect_request_error(fields, Code::unsupported_connect);
    fields = base();
    add(fields, ":protocol", "websocket");
    expect_request_error(fields, Code::unsupported_connect);
    fields = base();
    fields.erase(fields.begin() + 1);
    expect_request_error(fields, Code::missing_pseudo_header);
    fields = base();
    fields[0].value = "BAD METHOD";
    expect_request_error(fields, Code::invalid_method);
    fields = base();
    fields[1].value = "1https";
    expect_request_error(fields, Code::invalid_scheme);
    fields = base();
    fields[3].value = "/a#fragment";
    expect_request_error(fields, Code::invalid_path);
    fields = base();
    fields[2].value = "user@example.com";
    expect_request_error(fields, Code::invalid_authority);
    fields[2].value = "[::1]:443";
    CHECK(request_from_http2(fields));
    fields[2].value = "[::1";
    expect_request_error(fields, Code::invalid_authority);
}
void test_regular_headers() {
    auto fields = base();
    add(fields, "Accept", "text/plain");
    expect_request_error(fields, Code::invalid_name);
    fields = base();
    add(fields, "bad name", "x");
    expect_request_error(fields, Code::invalid_name);
    fields = base();
    add(fields, "x-test", "a\r\nb");
    expect_request_error(fields, Code::invalid_value);
    fields = base();
    add(fields, "x-test", " padded");
    expect_request_error(fields, Code::invalid_value);
    for (const char* name : {"connection", "proxy-connection", "keep-alive",
                             "transfer-encoding", "upgrade", "http2-settings"}) {
        fields = base();
        add(fields, name, "x");
        expect_request_error(fields, Code::connection_specific_header);
    }
    fields = base();
    add(fields, "te", "gzip, trailers");
    expect_request_error(fields, Code::invalid_te);
    fields.back().value = "Trailers";
    CHECK(request_from_http2(fields));
    for (const char* value : {"", "-1", "+1", "1x", "1,", "18446744073709551616"}) {
        fields = base();
        add(fields, "content-length", value);
        expect_request_error(fields, Code::invalid_content_length);
    }
    fields = base();
    add(fields, "content-length", "0, 1");
    expect_request_error(fields, Code::conflicting_content_length);
    fields.back().value = "1";
    expect_request_error(fields, Code::content_length_mismatch);
    fields.back().value = "0";
    CHECK(request_from_http2(fields));
}
void test_response() {
    Response response;
    response.status = 201;
    CHECK(response.headers.append("Content-Type", "text/plain"));
    CHECK(response.headers.append("Connection", "X-Private, keep-alive"));
    CHECK(response.headers.append("X-Private", "secret"));
    CHECK(response.headers.append("Keep-Alive", "timeout=5"));
    CHECK(response.headers.append("Transfer-Encoding", "chunked"));
    CHECK(response.headers.append("Set-Cookie", "a=1"));
    CHECK(response.headers.append("Set-Cookie", "b=2"));
    CHECK(response.headers.append("Content-Length", "3"));
    response.body = {std::byte{1}, std::byte{2}, std::byte{3}};
    auto result = response_to_http2(response);
    CHECK(result);
    CHECK(result->size() == 5);
    CHECK((*result)[0].name == ":status");
    CHECK((*result)[0].value == "201");
    CHECK((*result)[1].name == "content-type");
    CHECK((*result)[2].name == "set-cookie");
    CHECK((*result)[3].value == "b=2");
    CHECK((*result)[4].name == "content-length");
    response.headers.erase("Content-Type");
    CHECK((*result)[1].value == "text/plain");
    CHECK(response.body.size() == 3);
    response.status = 101;
    result = response_to_http2(response);
    CHECK(!result && result.error().code == Code::invalid_status);
    response.status = 204;
    result = response_to_http2(response);
    CHECK(!result && result.error().code == Code::forbidden_content_length);
    response.status = 304;
    CHECK(response_to_http2(response));
    response.status = 600;
    result = response_to_http2(response);
    CHECK(!result && result.error().code == Code::invalid_status);

    Response conflicting;
    CHECK(conflicting.headers.append("Content-Length", "2"));
    CHECK(conflicting.headers.append("content-length", "3"));
    result = response_to_http2(conflicting);
    CHECK(!result && result.error().code == Code::conflicting_content_length);
    Response invalid_connection;
    CHECK(invalid_connection.headers.append("Connection", "bad option"));
    result = response_to_http2(invalid_connection);
    CHECK(!result && result.error().code == Code::invalid_connection_option);
    Response nominated;
    CHECK(nominated.headers.append("X-Test", "value"));
    CHECK(nominated.headers.append("Connection", "x-test"));
    CHECK(nominated.headers.append("TE", "trailers"));
    result = response_to_http2(nominated);
    CHECK(result && result->size() == 1);
}
void test_hpack_round_trip() {
    Response response;
    CHECK(response.headers.append("Content-Type", "application/json"));
    auto fields = response_to_http2(response);
    CHECK(fields);
    hpack::Encoder encoder;
    hpack::Decoder decoder;
    auto block = encoder.encode(*fields);
    CHECK(block);
    auto decoded = decoder.decode(*block);
    CHECK(decoded);
    CHECK(*decoded == *fields);
}
} // namespace

int main() {
    test_request();
    test_pseudo_headers();
    test_regular_headers();
    test_response();
    test_hpack_round_trip();
}
