// SPDX-License-Identifier: Apache-2.0
#include <iostream>
#include <string>
#include <vector>

// Feed UnicodeData.txt for Unicode 16.0.0 to this generator on stdin.
// The lookup only needs General_Category L* and N*.
int main() {
    std::vector<int> category(0x110000);
    std::string line;
    int open = -1, previous = -1;
    while (std::getline(std::cin, line)) {
        auto first = line.find(';');
        auto second = line.find(';', first + 1);
        if (first == std::string::npos || second == std::string::npos || line.size() < second + 4)
            return 1;
        int number = std::stoi(line.substr(0, first), nullptr, 16);
        if (number <= previous || number > 0x10ffff)
            return 2;
        previous = number;
        int value = line[second + 1] == 'L' ? 1 : line[second + 1] == 'N' ? 2 : 0;
        if (line.find(", First>") != std::string::npos) {
            if (open != -1)
                return 3;
            open = number;
            continue;
        }
        if ((line.find(", Last>") != std::string::npos) != (open != -1))
            return 4;
        for (int i = open != -1 ? open : number; i <= number; i++)
            category[i] = value;
        open = -1;
    }
    if (open != -1 || previous < 0x10fffd)
        return 5;
    std::cout
        << "// SPDX-License-Identifier: Unicode-3.0\n"
           "// Unicode 16.0.0 General_Category. See ../UNICODE-LICENSE.txt and tools/unicode.cpp.\n"
           "#pragma once\nnamespace dapo {\nstruct Range { unsigned first, last, type; };\n"
           "inline constexpr Range categories[] = {\n";
    int count = 0;
    for (int i = 0; i < 0x110000;) {
        int j = i + 1;
        while (j < 0x110000 && category[j] == category[i])
            ++j;
        if (category[i]) {
            std::cout << "{" << i << "," << j - 1 << "," << category[i] << "},";
            if (++count % 5 == 0)
                std::cout << "\n";
        }
        i = j;
    }
    std::cout << "\n};\n}\n";
}
