// SPDX-License-Identifier: Apache-2.0
#include <cx/fs/copy.hpp>
#include <iostream>
#include <string_view>

int main(int argc, char **argv) {
    if (argc != 3) {
        std::cerr << "usage: core-file-copy <source> <destination>\n";
        return 1;
    }
    auto source = cx::Path::from_utf8(std::string_view(argv[1]));
    auto destination = cx::Path::from_utf8(std::string_view(argv[2]));
    if (!source || !destination) {
        std::cerr << "invalid UTF-8 path\n";
        return 1;
    }
    auto copied = cx::fs::copy_file(*source, *destination);
    if (!copied) {
        std::cerr << copied.error().code() << '\n';
        return 1;
    }
    std::cout << "replaced destination with " << copied->captured << " captured bytes\n";
}
