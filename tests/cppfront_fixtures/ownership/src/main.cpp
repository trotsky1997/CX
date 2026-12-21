#include "owner.hpp"
#include <iostream>

int main() {
    int result = check_owners();
    if (result == 0) std::cout << "ownership 42\n";
    return result;
}
