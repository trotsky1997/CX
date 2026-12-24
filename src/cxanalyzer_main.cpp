// SPDX-License-Identifier: Apache-2.0
#include <cx/analyzer/command.hpp>
#include <iostream>
#ifdef _WIN32
#ifndef NOMINMAX
#define NOMINMAX
#endif
#include <windows.h>
#include <shellapi.h>
#endif
int main(int argc, char** argv) {
    try {
        std::vector<std::string> arguments;
#ifdef _WIN32
        (void)argc; (void)argv; int count = 0;
        auto wide = CommandLineToArgvW(GetCommandLineW(), &count);
        if (!wide) throw std::runtime_error("Cannot read Unicode analyzer arguments");
        struct Release { wchar_t** value; ~Release() { LocalFree(value); } } release{wide};
        for (int i = 0; i < count; ++i) { const auto value = std::filesystem::path(wide[i]).u8string(); arguments.emplace_back(reinterpret_cast<const char*>(value.data()), value.size()); }
#else
        arguments.assign(argv, argv + argc);
#endif
        return cx::analyzer::run_command(cx::analyzer::parse_arguments(arguments), std::cin, std::cout, std::cerr);
    } catch (const std::exception& error) { std::cerr << "CxAanalyzer: " << error.what() << '\n'; return 2; }
}
