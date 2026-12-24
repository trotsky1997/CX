// SPDX-License-Identifier: Apache-2.0
#include <cx/http.hpp>
#include <iostream>
#include <string_view>
int main(int argc, char** argv) {
    if (argc != 2) { std::cerr << "usage: http-request http://host/path\n"; return 2; }
    auto text = cx::TextView::check(std::string_view(argv[1]));
    if (!text) return 2;
    auto url = cx::http::Url::parse(*text);
    if (!url) return 2;
    auto response = cx::http::request(*url, cx::http::Request{});
    if (!response) { std::cerr << "request failed: " << response.error().operation << '\n'; return 1; }
    std::cout << response->status << ' ' << response->reason << '\n';
    for (auto byte : response->body) std::cout.put(static_cast<char>(std::to_integer<unsigned char>(byte)));
}
