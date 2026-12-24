// SPDX-License-Identifier: Apache-2.0
#include <cx/api/worker_http_forward.hpp>

#include <array>
#include <cassert>
#include <cstddef>
#include <string>
#include <thread>

namespace {

cx::net::Endpoint loopback_ephemeral() {
    return cx::net::Endpoint::from_ipv4(
        {std::byte{127}, std::byte{0}, std::byte{0}, std::byte{1}}, 0);
}

void rejects_invalid_inputs_without_connecting() {
    cx::http::Request request;
    request.target = "http://example.test/private";
    const auto local = cx::net::Endpoint::from_ipv4(
        {std::byte{127}, std::byte{0}, std::byte{0}, std::byte{1}}, 12345);
    auto response = cx::api::forward_worker_http(local, request);
    assert(response.status == 400);

    request.target = "/ok";
    const auto external = cx::net::Endpoint::from_ipv4(
        {std::byte{192}, std::byte{0}, std::byte{2}, std::byte{1}}, 12345);
    response = cx::api::forward_worker_http(external, request);
    assert(response.status == 403);
}

void forwards_end_to_end_headers_through_owned_local_handler() {
    auto listener_result = cx::net::listen(loopback_ephemeral());
    assert(listener_result);
    auto listener = std::move(*listener_result);
    auto endpoint_result = listener.local_endpoint();
    assert(endpoint_result);
    const auto endpoint = *endpoint_result;

    std::thread worker([listener = std::move(listener)]() mutable {
        const cx::http::Handler handler = [](const cx::http::Request& request) {
            cx::http::Response response;
            response.status = 200;
            response.reason = "OK";
            const auto value = request.headers.first("X-Forwarded-Test");
            assert(value && *value == "kept");
            assert(!request.headers.first("X-Connection-Secret"));
            const auto connection = request.headers.first("Connection");
            assert(!connection || *connection == "close");
            assert(request.target == "/worker/path?q=1");
            (void)response.headers.append("X-Worker", "local");
            (void)response.headers.append("Set-Cookie", "a=1");
            (void)response.headers.append("Set-Cookie", "b=2");
            return response;
        };
        auto served = cx::http::serve_one(listener, handler);
        assert(served);
    });

    cx::http::Request request;
    request.method = "GET";
    request.target = "/worker/path?q=1";
    (void)request.headers.append("Host", "attacker.invalid");
    (void)request.headers.append("X-Forwarded-Test", "kept");
    (void)request.headers.append("Connection", "X-Connection-Secret, keep-alive");
    (void)request.headers.append("X-Connection-Secret", "discard");
    auto response = cx::api::forward_worker_http(endpoint, request);
    worker.join();

    assert(response.status == 200);
    assert(response.headers.first("X-Worker") == "local");
    const auto cookies = response.headers.all("Set-Cookie");
    assert(cookies.size() == 2);
    assert(cookies[0] == "a=1" && cookies[1] == "b=2");
}

void removes_upstream_connection_nominations() {
    using namespace std::chrono_literals;
    auto listener = cx::net::listen(loopback_ephemeral());
    assert(listener);
    const auto endpoint = listener->local_endpoint();
    assert(endpoint);
    std::thread worker([&] {
        auto stream = listener->accept();
        assert(stream);
        assert(stream->set_read_timeout(5s) && stream->set_write_timeout(5s));
        std::array<std::byte,2048> input{};
        std::string received;
        while (received.find("\r\n\r\n") == std::string::npos) {
            const auto part = stream->read_some(input);
            assert(part && part->count);
            received.append(reinterpret_cast<const char*>(input.data()), part->count);
        }
        const std::string response = "HTTP/1.1 200 OK\r\nConnection: X-Internal-Only, close\r\n"
            "X-Internal-Only: discard\r\nX-Worker: raw\r\nContent-Length: 0\r\n\r\n";
        auto bytes = std::as_bytes(std::span(response.data(),response.size()));
        while (!bytes.empty()) { const auto written = stream->write_some(bytes); assert(written && *written); bytes = bytes.subspan(*written); }
    });
    cx::http::Request request;
    request.target = "/";
    cx::http::ClientOptions options; options.read_timeout = options.write_timeout = 5s;
    const auto response = cx::api::forward_worker_http(*endpoint, request, options);
    worker.join();
    assert(response.status == 200 && response.headers.first("X-Worker") == "raw");
    assert(!response.headers.first("X-Internal-Only"));
}

} // namespace

int main() {
    rejects_invalid_inputs_without_connecting();
    forwards_end_to_end_headers_through_owned_local_handler();
    removes_upstream_connection_nominations();
}
