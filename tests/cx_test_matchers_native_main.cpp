// SPDX-License-Identifier: Apache-2.0
#include <cx/test/unit.hpp>
#include <iostream>

int main() {
    const auto result = cx::test::run(cx::test::registry());
    for (const auto& test : result.tests) {
        if (test.status != cx::test::Status::failed) continue;
        for (const auto& event : test.events) {
            if (!event.passed)
                std::cerr << test.info.name << ": " << event.expression << " " << event.message << '\n';
        }
    }
    if (result.passed == 0) {
        std::cerr << "no matcher cases executed\n";
        return 1;
    }
    std::cout << result.passed << " matcher cases passed\n";
    return result.exit_code();
}
