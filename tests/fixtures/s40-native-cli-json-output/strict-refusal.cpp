// SPDX-License-Identifier: Apache-2.0
#include "cli_json_output.hpp"
int main(){const std::vector<std::string> args={"cx","--json=true"};return cx::cli::json_output(args).enabled?42:1;}
