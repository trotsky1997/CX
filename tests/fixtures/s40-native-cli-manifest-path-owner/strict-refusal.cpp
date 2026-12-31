// SPDX-License-Identifier: Apache-2.0
#include "cli_manifest_path_supported.hpp"
int main(){const std::string handler("run");return cx::cli::manifest_path_supported(handler)?42:1;}
