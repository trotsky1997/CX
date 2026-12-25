// SPDX-License-Identifier: Apache-2.0
#include "../src/cli_directory.hpp"
#include <cassert>

int main(int argc,char **argv) {
    using namespace cx;
    using namespace cx::cli;
    for (auto args : {Strings{"cx","-C","dir","--json","run","--","-C","x"},
                      Strings{"cx","--json","--directory=dir","run","--","-C","x"},
                      Strings{"cx","-Cdir","--json","run","--","-C","x"}}) {
        assert(take_directory(args)=="dir");
        assert((args==Strings{"cx","--json","run","--","-C","x"}));
    }
    for (auto args : {Strings{"cx","run","--cwd","-C"},
                      Strings{"cx","run","--","--directory=foo"},
                      Strings{"cx","--","-C","foo"},
                      Strings{"cx","run","-C","foo"}}) {
        const auto before=args;
        assert(!take_directory(args) && args==before);
    }
    for (auto args : {Strings{"cx","-C"},
                      Strings{"cx","--directory","--json","help"},
                      Strings{"cx","--directory="},
                      Strings{"cx","-C","foo","--json","--directory=bar"}}) {
        try { take_directory(args); assert(false); }
        catch (const Invalid &e) { assert(e.status==114); }
    }
    Strings attached{"cx","--directory=--json","help"};
    assert(take_directory(attached)=="--json");
    assert((attached==Strings{"cx","help"}));
    const auto start=fs::current_path();
    assert(argc==2);
    change_directory(argv[1]);
    assert(fs::current_path()==fs::canonical(cx::path(argv[1])));
    try { change_directory("cx-directory-nonexistent"); assert(false); }
    catch (const internal::Failure &e) { assert(e.code=="directory"); }
    fs::current_path(start);
    assert(directory_manifest()["scope"]=="global-prefix");
}
