// SPDX-License-Identifier: Apache-2.0
#include "cli_group_usage_owner.hpp"
int main(){const std::string group("toolchain");return cx::cli::owned_group_usage(group).empty()?1:42;}
