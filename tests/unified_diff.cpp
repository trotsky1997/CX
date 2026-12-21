// SPDX-License-Identifier: Apache-2.0
#include "unified_diff.hpp"
#include <iostream>
#include <charconv>
#ifdef _WIN32
#include <fcntl.h>
#include <io.h>
#endif

// A binary test harness so CRLF, embedded NUL and a missing final newline
// reach the exact implementation used by both CX preview commands.
int main(int argc, char **argv) {
#ifdef _WIN32
    _setmode(_fileno(stdin), _O_BINARY);
    _setmode(_fileno(stdout), _O_BINARY);
#endif
    auto budget = cx::preview::output_limit;
    if (argc > 2)
        return 4;
    if (argc == 2) {
        std::string_view text(argv[1]);
        auto [end, error] = std::from_chars(text.data(), text.data() + text.size(), budget);
        if (error != std::errc{} || end != text.data() + text.size())
            return 4;
    }
    std::size_t path, before, after;
    while (std::cin >> path >> before >> after) {
        if (std::cin.get() != '\n')
            return 2;
        std::string name(path, 0), left(before, 0), right(after, 0);
        if (!std::cin.read(name.data(), path) || !std::cin.read(left.data(), before) ||
            !std::cin.read(right.data(), after))
            return 3;
        try {
            auto data = cx::preview::unified(name, left, right, budget);
            std::cout << data.size() << '\n' << data;
        } catch (const cx::preview::OutputLimit &) {
            std::cout << "-2\n";
        } catch (const std::invalid_argument &) {
            std::cout << "-1\n";
        }
    }
    return !std::cin.eof();
}
