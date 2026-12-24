#include <cx/app/environment.hpp>
#include <iostream>
#include <string_view>

int main(int argc, char **argv) {
    if (argc != 2) {
        std::cerr << "usage: core-environment VARIABLE_NAME\n";
        return 2;
    }
    auto name = cx::TextView::check(std::string_view(argv[1]));
    if (!name) return 2;
    auto value = cx::app::env(*name);
    if (!value) {
        std::cerr << "environment read failed (code "
                  << static_cast<unsigned>(value.error().code()) << ")\n";
        return 1;
    }
    if (!*value) std::cout << "missing\n";
    else if ((**value).empty()) std::cout << "present (empty)\n";
    else std::cout << "present (" << (**value).byte_size() << " UTF-8 bytes)\n";
}
