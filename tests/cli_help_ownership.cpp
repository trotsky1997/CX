// SPDX-License-Identifier: Apache-2.0
#include "../src/cli_help_ownership.hpp"
#include "arguments.hpp"
#include <cassert>


int main() {
    using namespace cx;
    using namespace cx::cli;
    assert(help_ownership({"cx","--json","--help"},false,false,false).discovery);
    assert(!help_ownership({"cx","migrate","--out","--help"},true,false,false).discovery);
    assert(help_ownership({"cx","migrate","--out","--help"},true,false,false).requested);
    assert(!help_ownership({"cx","migrate","--","--help"},true,false,false).requested);
    assert(!help_ownership({"cx","migrate","--out=--help"},true,false,false).requested);
    assert(help_ownership({"cx","--version"},false,false,true).discovery);
    for (const auto value : {"--help","-h"}) {
        string out;
        bool json=false;
        Command cmd("migrate","Migrate");
        cmd.option("--out",out);
        cmd.flag("--json",json);
        try {
            cmd.parse({"cx","migrate","--json","--out",value});
            assert(false && "missing value accepted");
        } catch(const Invalid &e) {
            assert(e.status==114);
        }
    }
    string out;
    bool json=false;
    Command cmd("migrate","Migrate");
    cmd.option("--out",out);
    cmd.flag("--json",json);
    assert(!cmd.parse({"cx","migrate","--out=--help","--json","--help"}));
    assert(out=="--help" && json);
}
