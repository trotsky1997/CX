// SPDX-License-Identifier: Apache-2.0

#include <cx/http.hpp>
#include <cx/net.hpp>

#include <chrono>
#include <cstddef>
#include <iostream>
#include <string>
#include <thread>
#include <utility>
#include <vector>

namespace {

std::vector<std::byte> bytes_of(const std::string& text) {
    std::vector<std::byte> bytes;
    bytes.reserve(text.size());
    for (unsigned char ch : text) {
        bytes.push_back(static_cast<std::byte>(ch));
    }
    return bytes;
}

std::string string_of(const std::vector<std::byte>& bytes) {
    std::string text;
    text.reserve(bytes.size());
    for (std::byte byte : bytes) {
        text.push_back(static_cast<char>(std::to_integer<unsigned char>(byte)));
    }
    return text;
}

} // namespace

int main() {
    using namespace cx;
    using namespace std::chrono_literals;

    auto listener = net::listen(net::Endpoint::from_ipv4(
        {std::byte{127}, std::byte{0}, std::byte{0}, std::byte{1}}, 0));
    if (!listener) {
        std::cerr << "Could not listen on loopback.\n";
        return 1;
    }
    auto endpoint = listener->local_endpoint();
    if (!endpoint) {
        std::cerr << "Could not get the listener endpoint.\n";
        return 1;
    }

    const std::string address = "http://127.0.0.1:" +
        std::to_string(endpoint->port()) + "/echo";
    auto view = TextView::check(address);
    if (!view) {
        std::cerr << "Invalid URL text.\n";
        return 1;
    }
    auto url = http::Url::parse(*view);
    if (!url) {
        std::cerr << "Could not parse the loopback URL.\n";
        return 1;
    }

    const auto payload = bytes_of("Hello from the installed CX consumer");
    bool matched = false;
    http::Handler handler = [&](const http::Request& request) {
        matched = request.method == "POST" && request.target == "/echo" &&
            request.body == payload;
        http::Response response;
        if (!matched) {
            response.status = 400;
            response.reason = "Bad Request";
            response.body = bytes_of("Unexpected request");
        } else {
            response.body = request.body;
        }
        return response;
    };

    bool served = false;
    std::jthread server([&](std::stop_token stop) {
        http::ServerOptions options;
        options.read_timeout = 3s;
        options.write_timeout = 3s;
        options.cancellation = stop;
        served = static_cast<bool>(http::serve_one(*listener, handler, options));
    });

    http::Request request;
    request.method = "POST";
    request.body = payload;
    http::ClientOptions options;
    options.read_timeout = 3s;
    options.write_timeout = 3s;
    auto response = http::request(*url, std::move(request), options);
    if (!response) {
        server.request_stop();
    }
    server.join();

    if (!response) {
        std::cerr << "HTTP request failed: " << response.error().operation << '\n';
        return 1;
    }
    if (!served || !matched) {
        std::cerr << "The server did not complete the expected exchange.\n";
        return 1;
    }
    const std::string body = string_of(response->body);
    std::cout << "Status: " << response->status << '\n'
              << "Body: " << body << '\n';
    if (response->status != 200 || response->body != payload) {
        std::cerr << "Unexpected response.\n";
        return 1;
    }
    return 0;
}
