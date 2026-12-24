#include <cx/app/arguments.hpp>

#include <array>
#include <iostream>
#include <string_view>

int main(int argc, char **argv) {
    constexpr std::array specification{
        cx::app::ArgumentOption{"verbose", 'v', cx::app::ArgumentMode::flag},
        cx::app::ArgumentOption{"output", 'o', cx::app::ArgumentMode::value},
    };
    std::vector<std::string_view> arguments;
    for (int i = 1; i < argc; ++i) arguments.emplace_back(argv[i]);

    auto parsed = cx::app::parse_arguments(specification, arguments);
    if (!parsed) {
        std::cerr << "invalid command-line arguments at index "
                  << parsed.error().argument_index() << '\n';
        return 2;
    }
    const auto *outputs = parsed->find("output");
    std::cout << "verbose=" << (parsed->find("verbose") != nullptr)
              << " output-count=" << (outputs ? outputs->size() : 0)
              << " positional-count=" << parsed->positionals().size() << '\n';
}
