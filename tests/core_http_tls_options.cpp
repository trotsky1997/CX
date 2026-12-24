// SPDX-License-Identifier: Apache-2.0
// Safe TLS option defaults and local validation failures. These tests do not
// contact a host, alter certificate verification, or create certificates.

#include <cx/http/tls.hpp>
#include <cx/http/tls_stream.hpp>
#include <cx/http/url.hpp>

#include <cassert>
#include <chrono>
#include <cstddef>
#include <string_view>

namespace {

void test_tls_option_defaults() {
    const cx::http::TlsOptions options{};
    assert(!options.ca_bundle.has_value());
    assert(options.connect_timeout == std::chrono::milliseconds{10'000});
    assert(options.total_timeout == std::chrono::milliseconds{30'000});
    assert(!options.follow_redirects);
    assert(options.max_redirects == 5);
    assert(!options.proxy.has_value());
    assert(!options.allow_env_proxy);

    const cx::http::TlsClientOptions client_options{};
    assert(client_options.max_response_bytes == 16u * 1024u * 1024u);
    assert(client_options.max_status_line_bytes == 8192);

    const cx::http::TlsStreamOptions stream_options{};
    assert(stream_options.max_request_bytes == cx::http::default_stream_max_request_bytes);
    assert(stream_options.max_write_bytes == cx::http::default_stream_max_write_bytes);
    assert(stream_options.max_response_bytes == cx::http::default_stream_max_response_bytes);
    assert(stream_options.max_status_line_bytes == cx::http::default_stream_max_status_line_bytes);
    assert(stream_options.max_header_line_bytes == cx::http::default_stream_max_header_line_bytes);
}

void test_tls_request_rejects_plain_http_before_connecting() {
    auto parsed = cx::http::Url::parse("http://localhost/");
    assert(parsed);
    assert(!parsed.value().secure());

    // This is a local scheme validation failure; no request should be sent.
    auto result = cx::http::request_tls(parsed.value(), cx::http::Request{});
    assert(!result);
    assert(result.error().code == cx::http::ExchangeErrorCode::unsupported_tls);
}

void test_tls_stream_rejects_malformed_url() {
    auto result = cx::http::request_tls_stream(
        "not a URL", cx::http::Request{},
        [](std::span<const std::byte>) -> cx::Result<void, cx::http::StreamError> {
            assert(false && "chunk callback must not run for a malformed URL");
            return {};
        });
    assert(!result);
    assert(result.error().code == cx::http::StreamErrorCode::invalid_url);
}

} // namespace

int main() {
    test_tls_option_defaults();
    test_tls_request_rejects_plain_http_before_connecting();
    test_tls_stream_rejects_malformed_url();
}
