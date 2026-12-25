// SPDX-License-Identifier: Apache-2.0
#include "cmake_frontend.hpp"
#include <cassert>
#include <chrono>
using namespace cx;
using namespace cx::migration;
using namespace cx::migration::cmake;
int main() {
    const auto root=fs::temp_directory_path()/path("cx-migration-list-regex-"+std::to_string(std::chrono::steady_clock::now().time_since_epoch().count()));
    assert(fs::create_directory(root));struct Cleanup{Path root;~Cleanup(){std::error_code e;fs::remove_all(root,e);}} cleanup{root};
    Options opt;opt.arg="cmake";Context ctx(root,opt);Scope sc;Location at{"CMakeLists.txt",8,3};
    auto transform=[&](const Strings& a){list_transform(sc,a,at,ctx);};
    sc.put("items","a.cpp;shared.h;test_b.cpp;;image.png");sc.put("CMAKE_MATCH_0","retained");
    transform({"TRANSFORM","items","PREPEND","src/","REGEX","[.]cpp$","OUTPUT_VARIABLE","out"});
    assert(sc.value("out")=="src/a.cpp;shared.h;src/test_b.cpp;;image.png");
    assert(sc.value("items")=="a.cpp;shared.h;test_b.cpp;;image.png");
    assert(sc.value("CMAKE_MATCH_0")=="retained");
    transform({"TRANSFORM","out","TOUPPER","OUTPUT_VARIABLE","selected","REGEX","test_"});
    assert(sc.value("selected")=="src/a.cpp;shared.h;SRC/TEST_B.CPP;;image.png");
    transform({"TRANSFORM","out","APPEND","!","REGEX","^$"});
    assert(sc.value("out")=="src/a.cpp;shared.h;src/test_b.cpp;!;image.png");
    transform({"TRANSFORM","out","APPEND","!","REGEX","^does-not-exist$"});
    assert(sc.value("out")=="src/a.cpp;shared.h;src/test_b.cpp;!;image.png");
    transform({"TRANSFORM","absent","TOLOWER","REGEX","^a","OUTPUT_VARIABLE","empty"});
    assert(sc.vars.contains("empty") && sc.value("empty").empty() && !sc.vars.contains("absent"));
    auto reject=[&](const Strings& args,const string& code){
        auto prior=sc.value("out");bool rejected=false;
        try {transform(args);} catch(const internal::Failure& e) {
            assert(e.code==code);const auto& d=e.evidence.at("diagnostics").at(0);
            assert(d.at("file")==at.file && d.at("line")==at.line);rejected=true;
        }
        assert(rejected && sc.value("out")==prior);
    };
    reject({"TRANSFORM","out","TOUPPER","REGEX"},"migration-syntax");
    reject({"TRANSFORM","out","TOUPPER","REGEX","["},"migration-regex");
    reject({"TRANSFORM","absent","TOUPPER","OUTPUT_VARIABLE","out","REGEX","["},"migration-regex");
    reject({"TRANSFORM","out","TOUPPER","REGEX","a","AT","0"},"migration-syntax");
}
