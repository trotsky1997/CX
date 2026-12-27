// SPDX-License-Identifier: Apache-2.0
#pragma once
#include "cli_token_routes.hpp"
#include <cstddef>
#include <string>
#include <vector>

namespace cx::cli {
// Promote only the first non-selector, retaining the leading selectors
// and all later arguments in order. The "--" terminator is never moved.
inline void command_before_json(std::vector<std::string>& args) {
    std::size_t command=1;
    while(command<args.size()&&token_output_flag(args[command].data(),args[command].size()))
        ++command;
    if(command>=args.size()||args[command]=="--")return;
    // Adjacent selected string swaps transfer actual owners without
    // constructing a temporary counted string or changing vector storage.
    while(command>1){
        args[command].swap(args[command-1]);
        --command;
    }
}
} // namespace cx::cli
