// SPDX-License-Identifier: Apache-2.0
#include <cx/fs/file.hpp>
#include <array>
#include <cstddef>
#include <iostream>
#include <string_view>

int main(int argc, char **argv) {
    if (argc != 2) {
        std::cerr << "usage: core-file-position <input-file>\n";
        return 1;
    }
    auto path = cx::Path::from_utf8(std::string_view(argv[1]));
    if (!path) {
        std::cerr << path.error().code() << '\n';
        return 1;
    }
    auto input = cx::fs::open_read(*path);
    if (!input) {
        std::cerr << input.error().code() << '\n';
        return 1;
    }
    auto length = input->seek(0, cx::fs::SeekOrigin::end);
    if (!length) {
        std::cerr << length.error().code() << '\n';
        return 1;
    }
    std::cout << "file bytes: " << *length << '\n';
    auto beginning = input->seek(0, cx::fs::SeekOrigin::begin);
    if (!beginning) {
        std::cerr << beginning.error().code() << '\n';
        return 1;
    }
    std::array<std::byte, 64> prefix{};
    auto read = input->read_some(prefix);
    if (!read) {
        std::cerr << read.error().code() << '\n';
        return 1;
    }
    auto position = input->position();
    if (!position) {
        std::cerr << position.error().code() << '\n';
        return 1;
    }
    std::cout << "read prefix bytes: " << read->count
              << "; next position: " << *position << '\n';
    auto closed = input->close();
    if (!closed) {
        std::cerr << closed.error().code() << '\n';
        return 1;
    }
}
