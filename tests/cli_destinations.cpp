// SPDX-License-Identifier: Apache-2.0
#include "arguments.hpp"
#include <cassert>

int main() {
    cx::Path root;
    unsigned int index = 0;
    cx::cli::Command command("generate", "Generate");
    command.option("--root", root);
    command.option("--index", index)->between(1, 50);
    assert(command.parse({"cx", "generate", "--root", "some path", "--index=27"}));
    assert(cx::u8(root) == "some path" && index == 27);
    cx::cli::Command invalid("debug", "Debug");
    invalid.option("--index", index)->between(0, 5);
    try { (void)invalid.parse({"cx", "debug", "--index", "6"}); assert(false); }
    catch (const cx::cli::Invalid& error) { assert(error.status == 105); }
}
