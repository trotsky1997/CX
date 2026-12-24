// SPDX-License-Identifier: Apache-2.0
#include <cx/http.hpp>
#include <array>
#include <iostream>
int main() {
    const std::array<std::byte,4> loopback{std::byte{127},std::byte{0},std::byte{0},std::byte{1}};
    auto endpoint = cx::net::Endpoint::from_ipv4(loopback, 8080);
    auto listener = cx::net::listen(endpoint);
    if (!listener) return 1;
    std::cout << "serving one request on http://127.0.0.1:8080/\n";
    auto result = cx::http::serve_one(*listener, [](const cx::http::Request&) {
        cx::http::Response response;
        response.body = {std::byte{'o'},std::byte{'k'},std::byte{'\n'}};
        return response;
    });
    return result ? 0 : 1;
}
