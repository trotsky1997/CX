// SPDX-License-Identifier: Apache-2.0
#include "cli_json_command_order.hpp"
int main(){std::vector<std::string> args={"cx","--json","build"};cx::cli::command_before_json(args);return args[1]=="build"?42:1;}
