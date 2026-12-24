#include "generated/person.hpp"
#include <iostream>
int main() {
    example::Person person;
    person.id = 42;
    person.name = "local generated model";
    std::cout << person.id << ": " << person.name << '\n';
    return person.id == 42 ? 0 : 1;
}
