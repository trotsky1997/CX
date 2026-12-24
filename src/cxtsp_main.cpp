// SPDX-License-Identifier: Apache-2.0
#include "editor_cxtsp.hpp"
#include "logging_config.hpp"
#include <iostream>
#include <charconv>
#ifdef _WIN32
#ifndef NOMINMAX
#define NOMINMAX
#endif
#include <windows.h>
#include <shellapi.h>
#endif
namespace {
cx::Strings arguments(int argc, char** argv) {
#ifdef _WIN32
    (void)argc; (void)argv; cx::windows_environment();
    int count = 0;
    auto wide = CommandLineToArgvW(GetCommandLineW(), &count);
    if (!wide) throw std::runtime_error("Cannot read Unicode arguments");
    struct Release { wchar_t** value; ~Release() { LocalFree(value); } } release{wide};
    cx::Strings result;
    for (int i = 0; i < count; ++i) {
        const auto text = std::filesystem::path(wide[i]).u8string();
        result.emplace_back(reinterpret_cast<const char*>(text.data()), text.size());
    }
    return result;
#else
    return cx::Strings(argv, argv + argc);
#endif
}
}
int main(int argc, char** argv) {
    try {
        const auto args = arguments(argc, argv);
        cx::Options options; options.command = "tsp"; options.protocol_kind = "tsp";
        for (std::size_t i = 1; i < args.size(); ++i) {
            const auto& argument = args[i];
            if (argument == "--help" || argument == "-h") {
                std::cout << "CXTSP: Type Server Protocol for CPP/C++ and CPP2/Cpp2\n"
                    "Usage: cxtsp [--root PATH] [--facts FILE] [--target NAME] [--profile NAME]\n"
                    "             [--release] [--stdio | --transport ipc --endpoint NAME] [--read-only-connections N]\n"
                    "       cxtsp --capabilities | --help | --version\n"
                    "Native queries use explicit current CXC facts; absent types stay unavailable.\n";
                return 0;
            }
            if (argument == "--version") { std::cout << "CXTSP 1 (native CPP/CPP2; TSP 0.4.1)\n"; return 0; }
            if (argument == "--capabilities") { options.protocol_operation = "capabilities"; continue; }
            if (argument == "--stdio") { options.protocol_transport = "stdio"; continue; }
            if (argument == "--release") { options.release = true; continue; }
            const auto equal = argument.find('='); const auto key = argument.substr(0, equal);
            if (key != "--root" && key != "--facts" && key != "--target" && key != "--profile" && key != "--transport" && key != "--endpoint" && key != "--read-only-connections")
                throw std::runtime_error("Unknown CXTSP option: " + key);
            cx::string value;
            if (equal != cx::string::npos) value = argument.substr(equal + 1);
            else if (i + 1 < args.size() && !args[i + 1].starts_with("--")) value = args[++i];
            else throw std::runtime_error("Missing value for " + key);
            if (value.empty()) throw std::runtime_error("Empty value for " + key);
            if (key == "--read-only-connections") {
                const auto parsed=std::from_chars(value.data(),value.data()+value.size(),options.protocol_read_only_connections);
                if(parsed.ec!=std::errc{}||parsed.ptr!=value.data()+value.size()||!options.protocol_read_only_connections||options.protocol_read_only_connections>64)
                    throw std::runtime_error("Read-only connections must be 1 through 64");
            } else if (key == "--root") options.protocol_directory = value;
            else if (key == "--facts") options.protocol_facts = value;
            else if (key == "--target") options.target = value;
            else if (key == "--profile") options.profile = value;
            else if (key == "--transport") options.protocol_transport = value;
            else options.protocol_endpoint = value;
        }
        const auto root = options.protocol_directory.empty() ? cx::fs::current_path() : cx::path(options.protocol_directory);
        return cx::logging_config::logged_tool(root, "cxtsp", "tsp", [&] { return cx::editor::command(options); });
    } catch (const cx::editor::RpcFault& error) { std::cerr << "cxtsp[" << error.code << "]: " << error.what() << '\n'; }
      catch (const std::exception& error) { std::cerr << "cxtsp: " << error.what() << '\n'; }
    return 1;
}
