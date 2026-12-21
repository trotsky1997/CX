#include "api.hpp"
#include <iostream>

int main() {
    int result = bridge::checks();
    if (result == 0) std::cout << "interop 42\n";
    return result;
}
