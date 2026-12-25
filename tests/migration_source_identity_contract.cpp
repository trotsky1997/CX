// SPDX-License-Identifier: Apache-2.0
#include "migration_ir.hpp"
#include <cassert>
using namespace cx;
using namespace cx::migration;
int main() {
    const Location origin{"CMakeLists.txt", 19, 3};
    const Location second{"CMakeLists.txt", 24, 5};
    Target target;
    target.name = "sample";
    target.kind = "app";
    target.output = "sample";
    target.origin = origin;
    Usage usage;
    usage.defines = {"VALUE=1"};
    auto unit = [&](const char* file) { return Unit{file,origin,usage,false}; };
    auto check = [&](const char* first,const char* other) {
        target.units = {unit(first),{other,second,{},false}};
        auto n = target.config().at("native");
        assert(n.at("sources") == Json::array({first,other}));
        assert(n.at("perFile").at(first).at("defines") == Json::array({"VALUE=1"}));
        assert(!n.at("perFile").contains(other));
        assert(target.data().at("sources")[0].at("file") == first);
    };
    check("src/main.cpp","other/main.cpp");
    check("src//main.cpp","src/other.cpp");
    check("src/a.cpp","src/A.cpp"); // lexical, not Windows filesystem identity.
    auto rejects = [&](const char* first,const char* other,const char* msg) {
        target.units = {unit(first),{other,second,{},false}};
        bool rejected = false;
        try { (void)target.config(); }
        catch (const cx::internal::Failure& e) {
            assert(e.code == "migration-duplicate");
            const auto& d = e.evidence.at("diagnostics").at(0);
            assert(d.at("file") == "CMakeLists.txt" && d.at("line") == 24 &&
                   d.at("column") == 5 && d.at("message") == msg);
            rejected = true;
        }
        assert(rejected);
    };
    rejects("src/main.cpp","src/main.cpp","duplicate translation unit src/main.cpp");
    rejects("src/main.cpp","src//main.cpp","duplicate translation unit path src//main.cpp");
    rejects("src//main.cpp","src/main.cpp","duplicate translation unit path src/main.cpp");
    rejects("src//nested/main.cpp","src/nested///main.cpp","duplicate translation unit path src/nested///main.cpp");
}
