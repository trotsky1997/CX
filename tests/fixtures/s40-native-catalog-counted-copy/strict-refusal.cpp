// SPDX-License-Identifier: Apache-2.0
#include "cli_catalog_selection.hpp"
int main(){const auto owned=cx::cli::catalog_selection_copy(std::string_view("build"));return owned.empty()?1:42;}
