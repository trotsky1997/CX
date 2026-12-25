// SPDX-License-Identifier: Apache-2.0
#include "migration_ir.hpp"
#include <cassert>
using namespace cx;
using namespace cx::migration;
int main() {
    const Location origin{"CMakeLists.txt",19,3};
    Target target; target.name="viewer"; target.kind="app"; target.output="viewer";
    target.origin=origin; target.units={{"viewer.cpp",origin,{},false}};
    assert(target.data().at("auxiliary").empty());
    target.auxiliary={"include/header.hpp","cx-generated/Debug/config.hpp",
                      "assets/some data.txt","assets/caf\xc3\xa9.txt","viewer.cpp"};
    auto good=target.data();
    assert(good.at("auxiliary")==Json(target.auxiliary));
    assert(good.at("config").at("native").at("sources")==Json::array({"viewer.cpp"}));
    assert(!good.at("config").at("native").contains("auxiliary"));
    for(const auto& path : Strings{"","/absolute","C:/win","a:b","a\\b",
                                   "./header.hpp","a/../b","a/./b","dir/",
                                   ".","a\r","a\n",string("a\0b",3)}) {
        auto bad=target;
        bad.auxiliary.push_back(path);
        bool rejected=false;
        try { (void)bad.data(); }
        catch (const cx::internal::Failure& e) {
            assert(e.code=="migration-path");
            const auto& d=e.evidence.at("diagnostics").at(0);
            assert(d.at("file")=="CMakeLists.txt" && d.at("line")==19 && d.at("column")==3);
            assert(d.at("message")=="auxiliary input requires a relative file path with forward slashes");
            rejected=true;
        }
        assert(rejected);
    }
    assert(target.data()==good);
}
