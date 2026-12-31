// SPDX-License-Identifier: Apache-2.0
#include "cli_catalog_request.hpp"
#include "cli_catalog_selection.hpp"
int main(){const std::vector<std::string> args={"cx","build"};const std::string group;return cx::cli::catalog_selection_copy(cx::cli::catalog_command_request(args,false,false,group)).empty()?1:42;}
