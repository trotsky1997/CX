// Fixture for project planning; a future real build needs declared cx-api headers/libraries.
#include <cx/api/runner.hpp>
#include <iostream>
int main(int argc, char** argv) {
    std::vector<std::string_view> arguments;
    for (int i = 1; i < argc; ++i) arguments.emplace_back(argv[i]);
    const auto request = cx::api::parse_runner_arguments(arguments);
    if (!request) { std::cerr << request.error().detail << '\n'; return 2; }
    cx::api::App app;
    const auto result = cx::api::run(app, *request);
    if (!result) { std::cerr << result.error().detail << '\n'; return 1; }
    if (request->emit_openapi) std::cout << *result << '\n';
    return 0;
}
