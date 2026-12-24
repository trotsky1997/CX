// SPDX-License-Identifier: Apache-2.0
#include "cxdap.hpp"
#include "debug_entry.hpp"
#include <iostream>
#include "logging_config.hpp"
int main(int argc, char** argv) {
    try {
        const auto arguments = cx::debug::detail::component_arguments(argc, argv);
        cx::Options options; options.command = "dap";
        for (std::size_t i = 1; i < arguments.size(); ++i) {
            const auto& argument = arguments[i];
            if (argument == "--help" || argument == "-h") {
                std::cout << "CXDAP: owned local program debugging over framed stdio or local IPC\n"
                             "Usage: cxdap [--root PATH] [--stdio | --transport ipc --endpoint NAME]\n"; return 0;
            }
            if (argument == "--version") { std::cout << "CXDAP 1\n"; return 0; }
            if (argument == "--stdio") { options.protocol_transport = "stdio"; continue; }
            auto value = [&](const std::string& name) {
                if (argument.starts_with(name + "=")) {
                    auto result = argument.substr(name.size() + 1);
                    if (!result.empty()) return result;
                } else if (i + 1 < arguments.size() && !arguments[i + 1].starts_with("--")) {
                    return arguments[++i];
                }
                throw std::runtime_error(name + " needs a nonempty value");
            };
            if (argument == "--root" || argument.starts_with("--root=")) options.protocol_directory = value("--root");
            else if (argument == "--transport" || argument.starts_with("--transport=")) options.protocol_transport = value("--transport");
            else if (argument == "--endpoint" || argument.starts_with("--endpoint=")) options.protocol_endpoint = value("--endpoint");
            else throw std::runtime_error("unknown CXDAP option: " + argument);
        }
        const auto directory=options.protocol_directory.empty()?cx::fs::current_path():cx::path(options.protocol_directory);
        return cx::logging_config::logged_tool(directory,"cxdap","", [&]{return cx::debug::cxdap(options);});
    } catch (const std::exception& error) { std::cerr << "cxdap: " << error.what() << '\n'; return 1; }
}
