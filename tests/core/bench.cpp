// SPDX-License-Identifier: Apache-2.0
#include <cx/core/io.hpp>
#include <algorithm>
#include <array>
#include <chrono>
#include <cstdint>
#include <filesystem>
#include <fstream>
#include <iostream>
#include <string>

namespace c = cx::core;
namespace fs = std::filesystem;

// std::filesystem::copy_file hides its buffer. This standard-library baseline
// exposes the live payload held by the copy loop, just like CX's transfer.
// Filebuf internals and OS caches are outside the scope of both measurements.
static bool standard_copy(std::size_t& peak) {
    std::ifstream input("src", std::ios::binary);
    std::ofstream output("dst", std::ios::binary);
    if (!input || !output) return false;
    std::array<char, 65536> block;
    while (input) {
        input.read(block.data(), block.size());
        auto count = input.gcount();
        if (count > 0) {
            peak = std::max(peak, static_cast<std::size_t>(count));
            if (!output.write(block.data(), count)) return false;
        }
    }
    output.close();
    return input.eof() && !input.bad() && output.good();
}

static bool matches(const std::string& original) {
    std::ifstream output("dst", std::ios::binary);
    std::string bytes(original.size(), '\0');
    if (!output.read(bytes.data(), bytes.size()) || bytes != original) return false;
    return output.peek() == std::char_traits<char>::eof() && !output.bad();
}

int main() {
    using Clock = std::chrono::steady_clock;
    for (std::size_t size : {4096u, 8u << 20}) {
        // Repeated bytes would not detect reordered or duplicated blocks.
        std::string bytes(size, '\0');
        std::uint32_t state = 12345;
        for (char& byte : bytes) {
            state = state * 1664525u + 1013904223u;
            byte = static_cast<char>(state >> 24);
        }
        std::ofstream src("src", std::ios::binary);
        src.write(bytes.data(), bytes.size());
        src.close();
        if (!src) return 1;
        for (int trial = 0; trial < 5; ++trial) {
            for (int i = 0; i < 3; ++i) {
                int method = (i + trial) % 3;
                fs::remove("dst");
                bool accelerated = false;
                std::size_t peak = 0;
                auto begin = Clock::now();
                if (method == 0) {
                    if (!standard_copy(peak)) return 2;
                } else {
                    auto result = cx::write("dst", cx::file("src"),
                                            {.mode = c::Mode::create_new, .fast = method == 1});
                    if (!result || result->bytes != size) return 3;
                    accelerated = result->accelerated;
                    peak = result->peak_buffered;
                }
                auto elapsed = std::chrono::duration_cast<std::chrono::nanoseconds>(Clock::now() - begin);
                if (elapsed.count() <= 0 || !matches(bytes)) return 4;
                const auto limit = std::min<std::size_t>(65536, size);
                if (peak > limit || (!accelerated && !peak) || (method != 1 && accelerated)) return 5;
                auto rate = size * 1'000'000'000ULL / elapsed.count();
                std::cout << size << ' ' << method << ' ' << accelerated << ' '
                          << elapsed.count() << ' ' << peak << ' ' << rate << '\n';
            }
        }
    }
}
