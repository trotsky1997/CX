// SPDX-License-Identifier: Apache-2.0
#include "cx/http/body.hpp"
#include "cx/http/codec.hpp"

#include <array>
#include <cstddef>
#include <iostream>
#include <string_view>

int main() {
    using namespace cx::http;
    constexpr std::string_view request =
        "POST /items HTTP/1.1\r\nHost: example.invalid\r\n"
        "Content-Length: 4\r\n\r\ndata";
    auto head = parse_request_head(cx::Bytes{
        reinterpret_cast<const std::byte*>(request.data()), request.size()});
    if (!head || !head.value()) return 1;

    BodyDecoder decoder(head.value()->body);
    const auto body_offset = head.value()->consumed;
    auto body = decoder.feed(cx::Bytes{
        reinterpret_cast<const std::byte*>(request.data() + body_offset),
        request.size() - body_offset});
    if (!body || !body.value().complete) return 1;
    auto decoded = std::move(decoder).take_text();
    if (!decoded) return 1;
    std::cout << head.value()->method << ' ' << head.value()->target
              << " body=" << decoded.value().utf8() << '\n';

    constexpr std::string_view response =
        "HTTP/1.1 204 No Content\r\nDate: Mon, 01 Jan 2024 00:00:00 GMT\r\n\r\n";
    auto response_head = parse_response_head(cx::Bytes{
        reinterpret_cast<const std::byte*>(response.data()), response.size()});
    if (!response_head || !response_head.value()) return 1;
    std::cout << "response status=" << response_head.value()->status << '\n';
    return 0;
}
