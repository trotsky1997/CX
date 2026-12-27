// SPDX-License-Identifier: Apache-2.0
#include "cli_manifest_material.hpp"
int main(){const std::string owner("build");const auto path=cx::cli::cli_manifest_command_path(owner);return path.size()==1?42:1;}
