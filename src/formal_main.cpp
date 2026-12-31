// SPDX-License-Identifier: Apache-2.0
// Focused entry for the genuine command while complete CX Native linking
// remains pending. Exactly the canonical parser and command implementation.
#include "formal_command.hpp"
int main(int argc,char** argv) {
    std::vector<std::string> args;
    for(int i=0;i<argc;++i)args.push_back(argv[i]);
    return cx::formal::entry(args);
}
