// SPDX-License-Identifier: Apache-2.0

#include <cx/http/exchange.hpp>
#include <cx/net/endpoint.hpp>
#include <cx/net/tcp.hpp>

#include <array>
#include <cassert>
#include <chrono>
#include <cstddef>
#include <string>
#include <thread>
#include <vector>

namespace {

std::vector<std::byte> bytes_of(const std::string& text) {
    std::vector<std::byte> bytes;
    for (unsigned char ch : text) bytes.push_back(static_cast<std::byte>(ch));
    return bytes;
}

std::string string_of(const std::vector<std::byte>& bytes) {
    std::string text;
    for (std::byte byte : bytes) text.push_back(static_cast<char>(std::to_integer<unsigned char>(byte)));
    return text;
}

void test_accepted_connection_request_response() {
    using namespace cx;
    using namespace cx::http;
    auto listener_result = net::listen(net::Endpoint::from_ipv4(
        {std::byte{127}, std::byte{0}, std::byte{0}, std::byte{1}}, 0));
    assert(listener_result);
    net::Listener listener = std::move(*listener_result);
    auto endpoint = listener.local_endpoint();
    assert(endpoint);

    auto client_result = net::connect(*endpoint);
    assert(client_result);
    net::TcpStream client = std::move(*client_result);
    auto accepted_result = listener.accept();
    assert(accepted_result);

    bool called = false;
    Handler handler = [&](const Request& request) {
        called = request.method == "POST" && request.target == "/direct" &&
                 string_of(request.body) == "payload";
        Response response;
        response.status = 200;
        response.reason = "OK";
        response.body = bytes_of("served");
        return response;
    };

    const std::string wire = "POST /direct HTTP/1.1\r\nHost: localhost\r\nContent-Length: 7\r\n\r\npayload";
    auto request_bytes = bytes_of(wire);
    std::size_t sent = 0;
    while (sent < request_bytes.size()) {
        auto n = client.write_some(Bytes{request_bytes.data() + sent, request_bytes.size() - sent});
        assert(n && *n > 0);
        sent += *n;
    }
    assert(client.shutdown_write());

    Result<void, ExchangeError> served;
    std::thread server([&] { served = serve_connection(std::move(*accepted_result), handler); });
    std::array<std::byte, 2048> buffer{};
    std::string response_wire;
    for (;;) {
        auto read = client.read_some(MutableBytes{buffer.data(), buffer.size()});
        assert(read);
        if (read->count == 0) break;
        for (std::size_t i = 0; i < read->count; ++i)
            response_wire.push_back(static_cast<char>(std::to_integer<unsigned char>(buffer[i])));
    }
    server.join();
    assert(served);
    assert(called);
    assert(response_wire.find("HTTP/1.1 200 OK\r\n") == 0);
    assert(response_wire.find("Content-Length: 6\r\n") != std::string::npos);
    assert(response_wire.ends_with("\r\n\r\nserved"));
}

void test_selected_connection_read_timeout() {
    using namespace cx;
    using namespace cx::http;
    auto listener_result = net::listen(net::Endpoint::from_ipv4(
        {std::byte{127}, std::byte{0}, std::byte{0}, std::byte{1}}, 0));
    assert(listener_result);
    net::Listener listener = std::move(*listener_result);
    auto endpoint = listener.local_endpoint();
    assert(endpoint);
    auto client_result = net::connect(*endpoint);
    assert(client_result);
    net::TcpStream client = std::move(*client_result);
    auto accepted_result = listener.accept();
    assert(accepted_result);

    Handler handler = [](const Request&) { return Response{}; };
    ServerOptions options;
    options.read_timeout = std::chrono::milliseconds(25);
    auto served = serve_connection(std::move(*accepted_result), handler, options);
    assert(!served);
    assert(served.error().code == ExchangeErrorCode::read);
    assert(client.close());
}

} // namespace

int main() {
    test_accepted_connection_request_response();
    test_selected_connection_read_timeout();
}
