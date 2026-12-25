// SPDX-License-Identifier: Apache-2.0
#include "cmake_frontend.hpp"
#include <cassert>
using namespace cx;
using namespace cx::migration;
using namespace cx::migration::cmake;
int main() {
    const Location at{"CMakeLists.txt",8,2};
    assert(lower_link_options("LINKER:SHELL:-z relro",at)==Strings({"-Wl,-z,relro"}));
    assert(lower_link_options("LINKER:-z,relro,--gc-sections,-z,now",at)==
        Strings({"-Wl,-z,relro","-Wl,--gc-sections","-Wl,-z,now"}));
    assert(lower_link_options("LINKER:SHELL:--as-needed --no-as-needed --as-needed",at)==
        Strings({"-Wl,--as-needed","-Wl,--no-as-needed","-Wl,--as-needed"}));
    assert(lower_link_options("SHELL:LINKER:-z,relro LINKER:--gc-sections -pthread",at)==
        Strings({"-Wl,-z,relro","-Wl,--gc-sections","-pthread"}));
    assert(lower_link_options("SHELL:-pthread -s",at)==Strings({"-pthread","-s"}));
    for (const string bad : {"LINKER:", "LINKER:-z", "LINKER:-z,", "LINKER:--gc-sections,",
                             "LINKER:SHELL:-z,relro", "LINKER:--unknown-option", "LINKER:SHELL:-z unknown"}) {
        try {(void)lower_link_options(bad,at);assert(false);}
        catch(const internal::Failure& e){assert(e.code=="migration-option");}
    }
}
