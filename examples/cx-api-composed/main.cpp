// SPDX-License-Identifier: Apache-2.0
#include "application.hpp"
#include <iostream>

int main(int argc, char** argv) {
    cx::api::App app;
    auto added = cx_api_composed_example::configure(app);
    if (!added) { std::cerr << added.error().detail << '\n'; return 2; }
    const cx::api::OpenApiInfo info{"CX composed API", "1.0",
        "Nested routes, model validation, enum binding and language negotiation"};
    if (!cx::api::expose_openapi(app, info) || !cx::api::mount_docs(app, info, true)) return 2;
    std::vector<std::string_view> arguments;
    for (int i = 1; i < argc; ++i) arguments.emplace_back(argv[i]);
    auto options = cx::api::parse_runner_arguments(arguments);
    if (!options) { std::cerr << options.error().detail << '\n'; return 2; }
    auto result = cx::api::run(app, *options, {}, {}, info);
    if (!result) { std::cerr << result.error().detail << '\n'; return 1; }
    if (options->emit_openapi) std::cout << *result << '\n';
    return 0;
}
