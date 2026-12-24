// SPDX-License-Identifier: Apache-2.0
#include <cx/fs/atomic_stream.hpp>

#include <array>
#include <cstddef>
#include <iostream>
#include <string_view>

int main(int argc, char **argv) {
    if (argc != 3) {
        std::cerr << "Usage: core-atomic-stream <source-path> <destination-path>\n";
        return 2;
    }

    auto source_path = cx::Path::from_utf8(std::string_view(argv[1]));
    if (!source_path) {
        std::cerr << "The source path is not valid UTF-8 or contains a NUL byte.\n";
        return 2;
    }

    auto destination_path = cx::Path::from_utf8(std::string_view(argv[2]));
    if (!destination_path) {
        std::cerr << "The destination path is not valid UTF-8 or contains a NUL byte.\n";
        return 2;
    }

    auto source = cx::fs::open_read(*source_path);
    if (!source) {
        std::cerr << source.error().message() << "\n";
        return 1;
    }

    std::array<std::byte, 512> scratch{};
    auto replaced = cx::fs::write_atomic_from(*destination_path, *source, scratch);
    auto closed = source->close();

    if (!replaced) {
        std::cerr << replaced.error().message()
                  << " (consumed=" << replaced.error().consumed
                  << ", accepted=" << replaced.error().accepted
                  << ", pending=" << replaced.error().pending << ")\n";
        return 1;
    }
    if (!closed) {
        std::cerr << closed.error().message() << "\n";
        return 1;
    }

    std::cout << "Streamed " << replaced->accepted << " bytes into destination.\n";
    return 0;
}
