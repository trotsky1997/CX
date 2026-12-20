#include "sum.hpp"
#include <cx/dispatch.hpp>
#include <iostream>
#include <vector>

int main(int argc, char** argv) {
    std::string_view bucket = argc > 1 ? argv[1] : "small";
    auto backend = cx::dispatch("sum", bucket);
    if (!backend) {
        std::cerr << "No reviewed policy for this input\n";
        return 2;
    }
    std::vector<std::uint8_t> pixels(bucket == "small" ? 256 : 65536);
    for (std::size_t i = 0; i < pixels.size(); ++i) pixels[i] = static_cast<std::uint8_t>(i);
    auto result = demo::sum(*backend, pixels);
    if (!result) return 1;
    std::cout << *backend << " " << *result << "\n";
}
