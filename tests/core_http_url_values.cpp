// SPDX-License-Identifier: Apache-2.0

#include "cx/http/url.hpp"

#include <cassert>
#include <string>
#include <string_view>

namespace {

cx::TextView text_view(std::string_view value) {
    auto checked = cx::TextView::check(value);
    assert(checked.has_value());
    return *checked;
}

void test_absolute_http_and_https_values() {
    auto http = cx::http::Url::parse(text_view("http://example.test"));
    assert(http.has_value());
    assert(http->scheme() == "http");
    assert(http->host() == "example.test");
    assert(http->path() == "/");
    assert(http->query().empty());
    assert(http->fragment().empty());
    assert(http->port() == 80);
    assert(!http->explicit_port());
    assert(!http->secure());
    assert(http->request_target() == "/");

    auto https = cx::http::Url::parse(
        text_view("https://Example.test:8443/api/items?limit=5#results"));
    assert(https.has_value());
    assert(https->scheme() == "https");
    assert(https->host() == "Example.test");
    assert(https->path() == "/api/items");
    assert(https->query() == "limit=5");
    assert(https->fragment() == "results");
    assert(https->port() == 8443);
    assert(https->explicit_port());
    assert(https->secure());
    assert(https->request_target() == "/api/items?limit=5");
}

void test_ipv6_authority_and_port() {
    auto parsed = cx::http::Url::parse(
        text_view("http://[2001:db8::1]:8080/status"));
    assert(parsed.has_value());
    assert(parsed->host() == "[2001:db8::1]");
    assert(parsed->port() == 8080);
    assert(parsed->explicit_port());
    assert(parsed->path() == "/status");
}

void test_query_fragment_and_percent_escapes() {
    auto parsed = cx::http::Url::parse(
        text_view("https://example.test/a%2Fb?q=x%20y&next=%2Fz#part%23two"));
    assert(parsed.has_value());
    assert(parsed->path() == "/a%2Fb");
    assert(parsed->query() == "q=x%20y&next=%2Fz");
    assert(parsed->fragment() == "part%23two");
    assert(parsed->request_target() == "/a%2Fb?q=x%20y&next=%2Fz");
}

void test_parse_result_owns_values() {
    cx::http::Url parsed = [&] {
        std::string input = "https://owned.test/path?key=value#section";
        auto result = cx::http::Url::parse(text_view(input));
        assert(result.has_value());
        return std::move(*result);
    }();

    // The input string has been destroyed; parsed components must remain valid.
    assert(parsed.scheme() == "https");
    assert(parsed.host() == "owned.test");
    assert(parsed.path() == "/path");
    assert(parsed.query() == "key=value");
    assert(parsed.fragment() == "section");
}

void expect_error(std::string_view input, cx::http::UrlError expected) {
    auto result = cx::http::Url::parse(text_view(input));
    assert(!result.has_value());
    assert(result.error() == expected);
}

void test_structured_errors_for_rejected_inputs() {
    expect_error("ftp://example.test/path", cx::http::UrlError::unsupported_scheme);
    expect_error("http:///missing-host", cx::http::UrlError::invalid_authority);
    expect_error("http://bad host/path", cx::http::UrlError::invalid_host);
    expect_error("http://example.test:70000/path", cx::http::UrlError::invalid_port);
    expect_error("http://example.test:abc/path", cx::http::UrlError::invalid_port);

    const std::string with_control = "http://example.test/a\nb";
    auto control_text = cx::TextView::check(std::string_view(with_control));
    assert(control_text.has_value()); // ASCII control is valid UTF-8 text.
    auto control_result = cx::http::Url::parse(*control_text);
    assert(!control_result.has_value());
    assert(control_result.error() == cx::http::UrlError::invalid_input);
}

} // namespace

int main() {
    test_absolute_http_and_https_values();
    test_ipv6_authority_and_port();
    test_query_fragment_and_percent_escapes();
    test_parse_result_owns_values();
    test_structured_errors_for_rejected_inputs();
}
