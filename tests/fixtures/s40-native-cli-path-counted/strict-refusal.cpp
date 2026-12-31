// SPDX-License-Identifier: Apache-2.0
#include "cli_paths.hpp"
int main(){const auto path=cx::cli::canonical_path(std::string_view("build"));return path.size()==1?42:1;}
