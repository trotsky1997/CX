// SPDX-License-Identifier: Apache-2.0
#include "cli_directory_take.hpp"
int main(){std::vector<std::string> argv={"cx","-C","dir","run"};return cx::cli::take_directory(argv)?42:1;}
