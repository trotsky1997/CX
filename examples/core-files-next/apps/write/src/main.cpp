// SPDX-License-Identifier: Apache-2.0
#include <cx/fs/write.hpp>
#include <iostream>
#include <string_view>

int main(int argc, char **argv) {
    if (argc != 3) {
        std::cerr << "usage: core-file-write <output-file> <utf8-content>\n";
        return 1;
    }
    auto target = cx::Path::from_utf8(std::string_view(argv[1]));
    if (!target) {
        std::cerr << target.error().code() << '\n';
        return 1;
    }
    auto written = cx::fs::write_text(*target, std::string_view(argv[2]));
    if (!written) {
        std::cerr << written.error().code()
                  << "; confirmed bytes: " << written.error().accepted
                  << "; target may have changed: "
                  << written.error().targetMayHaveChanged << '\n';
        return 1;
    }
    std::cout << "written and closed: " << written->accepted << " bytes\n";
}
