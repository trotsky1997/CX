#include <cx/core/parse.hpp>

#include <iostream>
#include <string_view>

int main(int argc, char** argv) {
    if (argc < 2) {
        std::cout << "usage: core-parse-integer <integer>\n";
        return 0;
    }
    const auto checked = cx::TextView::check(std::string_view(argv[1]));
    if (!checked) {
        std::cout << "invalid UTF-8 at byte " << checked.error().byte_offset() << '\n';
        return 1;
    }
    const auto parsed = cx::parse_integer<long long>(*checked);
    if (!parsed) {
        std::cout << parsed.error().code() << " at byte "
                  << parsed.error().byte_offset() << '\n';
        return 1;
    }
    std::cout << "value: " << *parsed << '\n';
    return 0;
}
