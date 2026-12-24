// SPDX-License-Identifier: Apache-2.0
#pragma once
#include "context.hpp"
#include <istream>
#include <ostream>
namespace cx::analyzer {
struct Command {
    std::string operation = "analyze";
    Path directory, input, documents, query;
    std::vector<Path> facts, sources;
    bool json = true;
};
Command parse_arguments(const std::vector<std::string>& argv);
std::string usage();
int run_command(const Command&, std::istream&, std::ostream&, std::ostream&);
}
