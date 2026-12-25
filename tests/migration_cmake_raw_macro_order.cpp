// SPDX-License-Identifier: Apache-2.0
#include "cmake_frontend.hpp"
#include <cassert>
using namespace cx;
using namespace cx::migration;
using namespace cx::migration::cmake;
int main() {
    const Location at{"CMakeLists.txt",9,4};
    Usage raw;
    for(const string def:{"-DVALUE=1","OTHER=7","VALUE=2","VALUE=1","VALUE=1","OTHER=7"})
        apply_compile_definition(raw,def,at,true);
    assert(raw.defines==Strings({"VALUE=1","OTHER=7","VALUE=2","VALUE=1"}));
    apply_compile_definition(raw,"EMPTY=",at,true);
    apply_compile_definition(raw,"BARE",at,true);
    apply_compile_definition(raw,"-D",at,true);
    assert(raw.defines==Strings({"VALUE=1","OTHER=7","VALUE=2","VALUE=1","EMPTY=","BARE"}));
    Usage declarative;
    for(const string def:{"VALUE=1","VALUE=2","VALUE=1"})
        apply_compile_definition(declarative,def,at);
    assert(declarative.defines==Strings({"VALUE=1","VALUE=2"}));
    for(const string def:{"=bad","bad-name=1","BAD\n=1"}) {
        bool rejected=false;
        try {apply_compile_definition(raw,def,at,true);}
        catch(const internal::Failure& e) {
            assert(e.code=="migration-option");
            const auto& row=e.evidence.at("diagnostics").at(0);
            assert(row.at("file")==at.file && row.at("line")==at.line && row.at("column")==at.column);
            rejected=true;
        }
        assert(rejected);
    }
}
