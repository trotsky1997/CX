// SPDX-License-Identifier: Apache-2.0
#include <cx/fs/atomic.hpp>

#include <iostream>
#include <string_view>

int main(int argc, char **argv) {
    if (argc != 2) {
        std::cerr << "Usage: core-atomic-write <target-path>\n";
        return 2;
    }

    auto target = cx::Path::from_utf8(std::string_view(argv[1]));
    if (!target) {
        std::cerr << "The target path is not valid UTF-8 or contains a NUL byte.\n";
        return 2;
    }

    auto result = cx::fs::write_atomic(*target, "Replaced with cx::fs::write_atomic.\n");
    if (!result) {
        std::cerr << result.error().message() << "\n";
        return 1;
    }

    std::cout << "Replaced " << result->accepted_bytes() << " bytes.\n";
    return 0;
}
