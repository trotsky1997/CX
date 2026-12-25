// SPDX-License-Identifier: Apache-2.0
#include "cmake_frontend.hpp"
#include <cassert>
#include <chrono>
using namespace cx;
using namespace cx::migration;
using namespace cx::migration::cmake;
int main() {
    const auto root=fs::temp_directory_path()/path("cx-migration-list-replace-"+std::to_string(std::chrono::steady_clock::now().time_since_epoch().count()));
    assert(fs::create_directory(root));struct Cleanup{Path root;~Cleanup(){std::error_code e;fs::remove_all(root,e);}} cleanup{root};
    Options opt;opt.arg="cmake";Context ctx(root,opt);Scope sc;Location at{"CMakeLists.txt",8,3};
    auto transform=[&](const Strings& a){list_transform(sc,a,at,ctx);};
    sc.put("items","a.in;shared.cpp;b.in");sc.put("CMAKE_MATCH_0","retained");
    transform({"TRANSFORM","items","REPLACE","(.*)[.]in$","src/\\1.cpp","REGEX","[.]in$","OUTPUT_VARIABLE","out"});
    assert(sc.value("out")=="src/a.cpp;shared.cpp;src/b.cpp" && sc.value("items")=="a.in;shared.cpp;b.in");
    assert(sc.value("CMAKE_MATCH_0")=="retained");
    sc.put("repeat","a1a2;a3");transform({"TRANSFORM","repeat","REPLACE","a([0-9])","x\\1"});
    assert(sc.value("repeat")=="x1x2;x3");
    sc.put("escaped","a;b");transform({"TRANSFORM","escaped","REPLACE","a","\\n\\\\x","AT","0"});
    assert(sc.value("escaped")=="\n\\x;b");
    sc.put("empty","a;b");transform({"TRANSFORM","empty","REPLACE","a",""});
    assert(sc.value("empty")==";b");
    sc.put("no_match","a;b");transform({"TRANSFORM","no_match","REPLACE","z","x"});
    assert(sc.value("no_match")=="a;b");
    auto reject=[&](const Strings& args,const string& code){
        auto prior=sc.value("out");bool rejected=false;
        try {transform(args);} catch(const internal::Failure& e) {
            assert(e.code==code);const auto& d=e.evidence.at("diagnostics").at(0);
            assert(d.at("file")==at.file && d.at("line")==at.line);rejected=true;
        }
        assert(rejected && sc.value("out")==prior);
    };
    reject({"TRANSFORM","out","REPLACE","x"},"migration-syntax");
    reject({"TRANSFORM","out","REPLACE","[","x"},"migration-regex");
    reject({"TRANSFORM","out","REPLACE","a","\\q"},"migration-regex");
    reject({"TRANSFORM","out","REPLACE","a","\\"},"migration-regex");
    reject({"TRANSFORM","out","REPLACE","^","x"},"migration-regex");
    reject({"TRANSFORM","out","REPLACE","a","\\1"},"migration-regex");
    reject({"TRANSFORM","out","REPLACE","(z)?a","\\1"},"migration-regex");
}
