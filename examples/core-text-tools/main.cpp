#include <cx/core/text_algorithms.hpp>

#include <iostream>
#include <string>

int main() {
    std::string line;
    std::getline(std::cin, line);
    auto checked = cx::TextView::check(std::string_view(line));
    if (!checked) {
        std::cerr << "Input is not valid UTF-8.\n";
        return 1;
    }

    const auto trimmed = cx::trim_ascii(*checked);
    constexpr auto delimiter = cx::TextView::check(",");
    auto pieces = cx::split(trimmed, *delimiter, {.keep_empty = false});
    if (!pieces) return 1;
    while (auto part = pieces->next()) {
        std::cout << part->utf8() << '\n';
    }
}
