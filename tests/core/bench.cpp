// SPDX-License-Identifier: Apache-2.0
#include <cx/core/io.hpp>
#include <chrono>
#include <iostream>
#include <fstream>
#include <vector>

namespace c = cx::core;
namespace fs = std::filesystem;
int main() {
    using Clock = std::chrono::steady_clock;
    for (std::size_t size : {4096u, 8u << 20}) {
        std::string bytes(size,'x');
        std::ofstream("src",std::ios::binary).write(bytes.data(),bytes.size());
        for (int trial = 0; trial < 5; ++trial) {
            for (int i = 0; i < 3; ++i) {
                int method = (i + trial) % 3;
                fs::remove("dst");
                bool accelerated = false;
                auto begin = Clock::now();
                if (method == 0) {
                    if (!fs::copy_file("src","dst")) return 1;
                } else {
                    auto result = cx::write("dst",cx::file("src"),
                                           {.mode=c::Mode::create_new,.fast=method==1});
                    if (!result || result->bytes != size) return 2;
                    accelerated = result->accelerated;
                }
                auto elapsed = std::chrono::duration_cast<std::chrono::nanoseconds>(Clock::now()-begin);
                if (cx::file("dst").text() != bytes) return 3;
                std::cout << size << ' ' << method << ' ' << accelerated << ' ' << elapsed.count() << '\n';
            }
        }
    }
}
