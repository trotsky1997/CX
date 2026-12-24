// SPDX-License-Identifier: Apache-2.0
#include <cx/app/process.hpp>
#include <iostream>

int main() {
    auto executable = cx::Text::from_utf8("tool");
    auto first = cx::Text::from_utf8("argument with spaces");
    auto second = cx::Text::from_utf8("café");
    if (!executable || !first || !second) return 2;
    cx::app::ProcessCommand command{std::move(*executable), {std::move(*first), std::move(*second)}, std::nullopt};
    auto result = cx::app::run(command);
    if (!result) {
        std::cerr << "Process launch or wait failed at stage " << static_cast<int>(result.error().stage()) << '\n';
        return 1;
    }
    if (result->termination == cx::app::ProcessTermination::signaled)
        std::cout << "terminated by signal " << result->value << '\n';
    else
        std::cout << "exit code " << result->value << '\n';
}
