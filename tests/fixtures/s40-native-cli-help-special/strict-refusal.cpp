// SPDX-License-Identifier: Apache-2.0
#include "cli_help_special.hpp"
int main(){const std::vector<std::string> path={"--all"};return cx::cli::classify_help_special(path)==cx::cli::HelpSpecial::all?42:1;}
