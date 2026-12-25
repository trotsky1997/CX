// SPDX-License-Identifier: Apache-2.0
#include "cmake_frontend.hpp"
#include <cassert>
#include <chrono>
using namespace cx;
using namespace cx::migration;
using namespace cx::migration::cmake;
int main() {
    const auto root=fs::temp_directory_path()/path("cx-migration-list-transform-"+std::to_string(std::chrono::steady_clock::now().time_since_epoch().count()));
    assert(fs::create_directory(root));
    struct Cleanup{Path root;~Cleanup(){std::error_code e;fs::remove_all(root,e);}} cleanup{root};
    Options opt;opt.arg="cmake";Context ctx(root,opt);Scope sc;
    const Location at{"CMakeLists.txt",8,3};
    auto transform=[&](const Strings& args){list_transform(sc,args,at,ctx);};
    sc.put("source","  MAIN.CPP ;UTIL.CPP;; helper.cpp ");
    transform({"TRANSFORM","source","STRIP","OUTPUT_VARIABLE","out"});
    assert(sc.value("out")=="MAIN.CPP;UTIL.CPP;;helper.cpp");
    assert(sc.value("source")=="  MAIN.CPP ;UTIL.CPP;; helper.cpp ");
    transform({"TRANSFORM","out","TOLOWER"});
    assert(sc.value("out")=="main.cpp;util.cpp;;helper.cpp");
    transform({"TRANSFORM","out","TOUPPER","OUTPUT_VARIABLE","upper"});
    assert(sc.value("upper")=="MAIN.CPP;UTIL.CPP;;HELPER.CPP");
    transform({"TRANSFORM","out","PREPEND","src/","OUTPUT_VARIABLE","prefixed"});
    assert(sc.value("prefixed")=="src/main.cpp;src/util.cpp;src/;src/helper.cpp");
    transform({"TRANSFORM","out","APPEND",".o"});
    assert(sc.value("out")=="main.cpp.o;util.cpp.o;.o;helper.cpp.o");
    transform({"TRANSFORM","undefined","TOUPPER","OUTPUT_VARIABLE","empty"});
    assert(sc.value("empty").empty() && sc.vars.contains("empty") && !sc.vars.contains("undefined"));
    auto reject=[&](const Strings& args,const string& code){
        const auto before=sc.value("out");
        bool rejected=false;
        try {transform(args);} catch(const internal::Failure& e) {
            assert(e.code==code);const auto& d=e.evidence.at("diagnostics").at(0);
            assert(d.at("file")==at.file && d.at("line")==at.line);rejected=true;
        }
        assert(rejected && sc.value("out")==before);
    };
    reject({"TRANSFORM","out"},"migration-syntax");
    reject({"TRANSFORM","out","APPEND"},"migration-syntax");
    reject({"TRANSFORM","out","TOUPPER","OUTPUT_VARIABLE"},"migration-unsupported");
    reject({"TRANSFORM","out","TOUPPER","REGEX"},"migration-syntax");
    reject({"TRANSFORM","out","REPLACE","x"},"migration-syntax");
}
