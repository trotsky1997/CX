// SPDX-License-Identifier: Apache-2.0
#include "cli_json_argument.hpp"
int main(){const std::string arg("--json=true");return cx::cli::json_argument(arg)?42:1;}
