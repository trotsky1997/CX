// SPDX-License-Identifier: Apache-2.0
#include "cli_owned_command_kind.hpp"
int main(){const std::string command("pkg");return cx::cli::is_group_command(command)?42:1;}
