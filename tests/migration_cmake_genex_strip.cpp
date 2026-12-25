// SPDX-License-Identifier: Apache-2.0
#include "cmake_frontend.hpp"
#include <cassert>
#include <chrono>
using namespace cx;
using namespace cx::migration;
using namespace cx::migration::cmake;
int main() {
    const auto root=fs::temp_directory_path()/path("cx-migration-genex-strip-"+std::to_string(std::chrono::steady_clock::now().time_since_epoch().count()));
    assert(fs::create_directory(root));struct Cleanup{Path root;~Cleanup(){std::error_code e;fs::remove_all(root,e);}} cleanup{root};
    Options opt;opt.arg="cmake";Context ctx(root,opt);Scope sc;Location at{"CMakeLists.txt",8,3};
    auto strip=[&](const Strings& a){string_genex_strip(sc,a,at,ctx);};
    strip({"GENEX_STRIP","before$<CONFIG>mid$<IF:$<CONFIG:Debug>,x,y>after","out"});
    assert(sc.value("out")=="beforemidafter");
    strip({"GENEX_STRIP",";;a;$<IF:$<BOOL:1>,b;c,d>;;e;","out"});
    assert(sc.value("out")=="a;e");
    strip({"GENEX_STRIP","literal > $<incomplete","out"});
    assert(sc.value("out")=="literal > $<incomplete");
    strip({"GENEX_STRIP","$<TARGET_PROPERTY:unknown>","out"});
    assert(sc.value("out").empty());
    strip({"GENEX_STRIP","a;;b;","out"});assert(sc.value("out")=="a;b");
    sc.put("items","$<CONFIG>;src/main$<IF:$<CONFIG:Debug>,d,r>.cpp;shared.cpp");
    list_transform(sc,{"TRANSFORM","items","GENEX_STRIP","AT","1","OUTPUT_VARIABLE","selected"},at,ctx);
    assert(sc.value("selected")=="$<CONFIG>;src/main.cpp;shared.cpp");
    assert(sc.value("items")=="$<CONFIG>;src/main$<IF:$<CONFIG:Debug>,d,r>.cpp;shared.cpp");
    list_transform(sc,{"TRANSFORM","items","GENEX_STRIP"},at,ctx);
    assert(sc.value("items")==";src/main.cpp;shared.cpp");
    auto reject=[&](const Strings& a){
        const auto prior=sc.value("out");bool rejected=false;
        try {strip(a);} catch(const internal::Failure& e) {
            assert(e.code=="migration-syntax");const auto& d=e.evidence.at("diagnostics").at(0);
            assert(d.at("file")==at.file && d.at("line")==at.line);rejected=true;
        }
        assert(rejected && sc.value("out")==prior);
    };
    reject({"GENEX_STRIP","a"});reject({"GENEX_STRIP","a","out","extra"});reject({"GENEX_STRIP","a",""});
}
