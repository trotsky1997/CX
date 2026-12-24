// SPDX-License-Identifier: Apache-2.0
#include <cx/fs/file.hpp>
#include <cx/fs/region.hpp>
#include <array>
#include <iostream>

int main(int argc, char **argv) {
    if (argc < 2) {
        std::cerr << "usage: core-region <input-file>\n";
        return 2;
    }
    auto path = cx::Path::from_utf8(argv[1]);
    if (!path) {
        std::cerr << "invalid input path\n";
        return 1;
    }
    auto opened = cx::fs::open_read(*path);
    if (!opened) {
        std::cerr << "could not open input file\n";
        return 1;
    }
    auto bounded = cx::fs::region(std::move(*opened), 0, 4096);
    if (!bounded) {
        std::cerr << "could not create file region\n";
        return 1;
    }
    std::array<std::byte, 512> buffer{};
    while (bounded->remaining() != 0) {
        auto step = bounded->read_some(buffer);
        if (!step) {
            std::cerr << "region read failed or input ended early\n";
            return 1;
        }
        if (step->count == 0) break;
        std::cout.write(reinterpret_cast<const char *>(buffer.data()),
                        static_cast<std::streamsize>(step->count));
    }
    auto closed = bounded->close();
    return closed ? 0 : 1;
}
