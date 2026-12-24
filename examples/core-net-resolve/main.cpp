// SPDX-License-Identifier: Apache-2.0
#include "cx/net/resolve.hpp"

#include <array>
#include <iostream>
#include <string_view>

int main(int argc, char** argv) {
    if (argc != 2) {
        std::cerr << "usage: core-net-resolve <hostname>\n";
        return 2;
    }

    auto host = cx::TextView::check(std::string_view(argv[1]));
    if (!host) {
        std::cerr << "invalid UTF-8 hostname\n";
        return 2;
    }

    auto result = cx::net::resolve(*host, 443);
    if (!result) {
        std::cerr << "name resolution failed (system code " << result.error().system_code << ")\n";
        return 1;
    }

    std::array<char, 96> buffer{};
    for (const auto& endpoint : result->endpoints) {
        const auto formatted = endpoint.format_into(buffer);
        if (formatted.required > buffer.size()) {
            std::cerr << "endpoint formatting buffer too small\n";
            return 1;
        }
        std::cout.write(buffer.data(), static_cast<std::streamsize>(formatted.written));
        std::cout << '\n';
    }
    if (result->truncated) std::cout << "results truncated\n";
    return 0;
}
