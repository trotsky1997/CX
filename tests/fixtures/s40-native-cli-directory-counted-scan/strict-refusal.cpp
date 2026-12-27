// SPDX-License-Identifier: Apache-2.0
#include "cli_directory.hpp"
int main(){cx::Strings argv={"cx","-C","dir","run"};return cx::cli::take_directory(argv)?42:1;}
