// SPDX-License-Identifier: Apache-2.0

#include <cx/http/exchange.hpp>
#include <cx/net/endpoint.hpp>
#include <cx/net/tcp.hpp>

#include <array>
#include <cassert>
#include <cstddef>
#include <string>
#include <thread>
#include <vector>

namespace {

std::vector<std::byte> bytes_of(const std::string& text) {
    std::vector<std::byte> result;
    result.reserve(text.size());
    for (unsigned char ch : text) {
        result.push_back(static_cast<std::byte>(ch));
    }
    return result;
}

std::string string_of(const std::vector<std::byte>& bytes) {
    std::string result;
    result.reserve(bytes.size());
    for (std::byte byte : bytes) {
        result.push_back(static_cast<char>(std::to_integer<unsigned char>(byte)));
    }
    return result;
}

void test_http_client_and_serve_one_loopback() {
    using namespace cx;
    using namespace cx::http;

    auto listener_result = net::listen(
        net::Endpoint::from_ipv4(
            {std::byte{127}, std::byte{0}, std::byte{0}, std::byte{1}}, 0));
    assert(listener_result);
    net::Listener listener = std::move(*listener_result);

    auto endpoint_result = listener.local_endpoint();
    assert(endpoint_result);
    const std::string url_text =
        "http://127.0.0.1:" + std::to_string(endpoint_result->port()) + "/unit-test?case=loopback";
    auto text_view = TextView::check(url_text);
    assert(text_view);
    auto url_result = Url::parse(*text_view);
    assert(url_result);
    Url url = std::move(*url_result);

    bool handler_called = false;
    bool handler_request_matches = false;
    Result<void, ExchangeError> server_result;
    Handler handler = [&](const Request& request) {
        handler_called = true;
        handler_request_matches =
            request.method == "POST" &&
            request.target == "/unit-test?case=loopback" &&
            string_of(request.body) == "loopback payload";

        Response response;
        response.status = 201;
        response.reason = "Created";
        assert(response.headers.set("X-Loopback-Test", "present"));
        response.body = bytes_of("loopback response");
        return response;
    };

    std::thread server([&] {
        server_result = serve_one(listener, handler);
    });

    Request request;
    request.method = "POST";
    request.body = bytes_of("loopback payload");
    auto response_result = http::request(url, std::move(request));
    server.join();

    assert(server_result);
    assert(handler_called);
    assert(handler_request_matches);
    assert(response_result);
    assert(response_result->status == 201);
    assert(response_result->reason == "Created");
    assert(response_result->headers.first("X-Loopback-Test") == "present");
    assert(response_result->headers.first("Content-Length") == "18");
    assert(response_result->headers.first("Connection") == "close");
    assert(string_of(response_result->body) == "loopback response");

    // HTTPS is rejected before any network connection is attempted.
    auto https_text_view = TextView::check("https://127.0.0.1/");
    assert(https_text_view);
    auto https_url_result = Url::parse(*https_text_view);
    assert(https_url_result);
    auto rejected = http::request(*https_url_result, Request{});
    assert(!rejected);
    assert(rejected.error().code == ExchangeErrorCode::unsupported_tls);
}

} // namespace

int main() {
    test_http_client_and_serve_one_loopback();
}
