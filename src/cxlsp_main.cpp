// SPDX-License-Identifier: Apache-2.0
#include "editor_protocol.hpp"
#include <iostream>
#include "logging_config.hpp"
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
    (void)argc; (void)argv;
    cx::windows_environment();
    int count = 0;
    auto wide = CommandLineToArgvW(GetCommandLineW(), &count);
    if (!wide) throw std::runtime_error("cannot read Unicode arguments");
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
void help() {
    std::cout << "CXLSP: local CX language service over framed stdio or local IPC\n"
                 "Usage: cxlsp [--root PATH] [--facts FILE] [--target NAME]\n"
                 "             [--profile NAME] [--release] [--stdio | --transport ipc --endpoint NAME]\n"
                 "       cxlsp --help | --version\n";
}
}
int main(int argc, char** argv) {
    try {
        const auto args = arguments(argc, argv);
        cx::Options options;
        options.command = "lsp";
        for (std::size_t i = 1; i < args.size(); ++i) {
            const auto& argument = args[i];
            if (argument == "--help" || argument == "-h") { help(); return 0; }
            if (argument == "--version") { std::cout << "CXLSP 1\n"; return 0; }
            if (argument == "--stdio") {options.protocol_transport="stdio";continue;}
            if (argument == "--release") { options.release = true; continue; }
            const auto equal = argument.find('=');
            const auto key = argument.substr(0, equal);
            if (key != "--root" && key != "--facts" && key != "--target" && key != "--profile" && key != "--transport" && key != "--endpoint")
                throw std::runtime_error("unknown CXLSP option: " + key);
            cx::string value;
            if (equal != cx::string::npos) value = argument.substr(equal + 1);
            else {
                if (i + 1 >= args.size() || args[i + 1].starts_with("--")) throw std::runtime_error("missing value for " + key);
                value = args[++i];
            }
            if (value.empty()) throw std::runtime_error("empty value for " + key);
            if (key == "--root") options.protocol_directory = value;
            else if (key == "--facts") options.protocol_facts = value;
            else if (key == "--target") options.target = value;
            else if (key == "--transport") options.protocol_transport = value;
            else if (key == "--endpoint") options.protocol_endpoint = value;
            else options.profile = value;
        }
        const auto directory=options.protocol_directory.empty()?cx::fs::current_path():cx::path(options.protocol_directory);
        return cx::logging_config::logged_tool(directory,"cxlsp","", [&]{return cx::editor::cxlsp(options);});
    } catch (const cx::editor::RpcFault& fault) {
        std::cerr << "cxlsp[" << fault.code << "] " << fault.what() << '\n';
    } catch (const std::exception& error) {
        std::cerr << "cxlsp: " << error.what() << '\n';
    }
    return 1;
}
