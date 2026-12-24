// SPDX-License-Identifier: Apache-2.0
#include "cxdap.hpp"
#include "debug_entry.hpp"
#include "cxdbg_materials.hpp"
#include "logging_config.hpp"
#include <charconv>
#include <iostream>
namespace {
int symbols(const cx::Strings& arguments) {
    cx::Options options;
    options.command = "debug"; options.arg = "symbols";
    for (std::size_t i=2; i<arguments.size(); ++i) {
        const auto& option = arguments[i];
        if (option == "--json") { options.json = true; continue; }
        if (option == "--help" || option == "-h") {
            std::cout << "Usage: cxdbg symbols --program FILE [--root DIR] [--symbols PDB] [--source PATH --line N [--column N] | --offset N | --dwarf-table string-offsets|address --offset BASE --index N | --symbol NAME | --symbol-prefix PREFIX | --type-index INDEX | --die-offset OFFSET] [--json]\n";
            return 0;
        }
        const auto equals = option.find('=');
        const auto name = option.substr(0, equals);
        cx::string value;
        if (equals != cx::string::npos) value = option.substr(equals+1);
        else {
            if (i+1 >= arguments.size()) throw std::runtime_error("symbols option needs a value: " + name);
            value = arguments[++i];
        }
        if (value.empty()) throw std::runtime_error("symbols option needs a nonempty value: " + name);
        if (name == "--program") options.debug_program = value;
        else if (name == "--symbols") options.debug_symbols = value;
        else if (name == "--source") options.debug_source = value;
        else if (name == "--symbol") options.debug_symbol = value;
        else if (name == "--symbol-prefix") options.debug_symbol_prefix = value;
        else if (name == "--type-index") options.debug_type_index = value;
        else if (name == "--die-offset") options.debug_die_offset = value;
        else if (name == "--offset") options.debug_offset = value;
        else if (name == "--root") options.debug_directory = value;
        else if(name=="--dwarf-table")options.debug_dwarf_table=value;
        else if(name=="--index"){auto parsed=cx::debug::debug_material_offset(value);if(!parsed)throw std::runtime_error("invalid DWARF index");options.debug_dwarf_index=*parsed;}
        else if (name == "--line" || name == "--column") {
            std::uint32_t number = 0;
            const auto parsed = std::from_chars(value.data(), value.data()+value.size(), number);
            if (parsed.ec != std::errc{} || parsed.ptr != value.data()+value.size() || !number)
                throw std::runtime_error(name + " needs a positive 32-bit number");
            (name == "--line" ? options.debug_line : options.debug_column) = number;
        } else throw std::runtime_error("unknown symbols option: " + name);
    }
    const auto directory = options.debug_directory.empty() ? cx::fs::current_path()
        : cx::fs::absolute(cx::path(options.debug_directory));
    return cx::logging_config::logged_tool(directory, "cxdbg.symbols", "",
        [&] { return cx::debug::symbols_command(options); });
}
}
int main(int argc, char** argv) {
    try {
        const auto arguments = cx::debug::detail::component_arguments(argc, argv);
        if (arguments.size() > 1 && arguments[1] == "symbols") return symbols(arguments);
        cx::Path program, directory = cx::fs::current_path();
        cx::Strings program_arguments;
        bool options = true, separator = false;
        for (std::size_t i = 1; i < arguments.size(); ++i) {
            const auto& argument = arguments[i];
            if (!program.empty()) {
                if (!separator && argument == "--") { separator = true; continue; }
                separator = true; program_arguments.push_back(argument); continue;
            }
            if (options && (argument == "--help" || argument == "-h")) {
                std::cout << "CXDBG: debug the explicitly chosen local program\n"
                             "Usage: cxdbg [--cwd PATH] PROGRAM [--] ARGS...\n"
                             "       cxdbg symbols --program FILE [--symbols PDB] [--json]\n"; return 0;
            }
            if (options && argument == "--version") { std::cout << "CXDBG 1\n"; return 0; }
            if (options && argument == "--") { options = false; continue; }
            if (options && (argument == "--cwd" || argument.starts_with("--cwd="))) {
                cx::string value;
                if (argument == "--cwd") {
                    if (i + 1 >= arguments.size()) throw std::runtime_error("--cwd needs a path");
                    value = arguments[++i];
                } else value = argument.substr(6);
                if (value.empty()) throw std::runtime_error("--cwd needs a nonempty path");
                directory = cx::path(value); continue;
            }
            if (options && argument.starts_with('-')) throw std::runtime_error("unknown CXDBG option: " + argument);
            program = cx::path(argument);
        }
        if (program.empty()) throw std::runtime_error("choose a local PROGRAM; use --help for usage");
        return cx::debug::cxdbg_cli(program, program_arguments, directory);
    } catch (const std::exception& error) { std::cerr << "cxdbg: " << error.what() << '\n'; return 1; }
}
