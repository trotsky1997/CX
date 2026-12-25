// SPDX-License-Identifier: Apache-2.0
#include "cmake_frontend.hpp"
#include <cassert>
#include <chrono>
using namespace cx;
using namespace cx::migration;
using namespace cx::migration::cmake;
int main() {
    const auto root=fs::temp_directory_path()/path("cx-migration-list-selector-"+std::to_string(std::chrono::steady_clock::now().time_since_epoch().count()));
    assert(fs::create_directory(root));
    struct Cleanup{Path root;~Cleanup(){std::error_code e;fs::remove_all(root,e);}} cleanup{root};
    Options opt;opt.arg="cmake";Context ctx(root,opt);Scope sc; Location at{"CMakeLists.txt",8,3};
    auto transform=[&](const Strings& args){list_transform(sc,args,at,ctx);};
    sc.put("source","A;B;C;D;E");
    transform({"TRANSFORM","source","TOLOWER","AT","0","-1","OUTPUT_VARIABLE","out"});
    assert(sc.value("out")=="a;B;C;D;e" && sc.value("source")=="A;B;C;D;E");
    transform({"TRANSFORM","source","APPEND","!","OUTPUT_VARIABLE","out","AT","1","1","-4"});
    assert(sc.value("out")=="A;B!!!;C;D;E");
    transform({"TRANSFORM","source","PREPEND","src/","FOR","0","-1","2","OUTPUT_VARIABLE","out"});
    assert(sc.value("out")=="src/A;B;src/C;D;src/E");
    transform({"TRANSFORM","out","TOLOWER","FOR","-3","-1"});
    assert(sc.value("out")=="src/A;B;src/c;d;src/e");
    sc.put("empty",";A;B");transform({"TRANSFORM","empty","TOLOWER","AT","-1"});
    assert(sc.value("empty")==";A;b");
    auto reject=[&](const Strings& args,const string& code){
        auto prior=sc.value("out");bool rejected=false;
        try {transform(args);} catch(const internal::Failure& e) {
            assert(e.code==code);const auto& d=e.evidence.at("diagnostics").at(0);
            assert(d.at("file")==at.file && d.at("line")==at.line);rejected=true;
        }
        assert(rejected && sc.value("out")==prior);
    };
    reject({"TRANSFORM","out","TOUPPER","AT"},"migration-syntax");
    reject({"TRANSFORM","out","TOUPPER","AT","0","5"},"migration-value");
    reject({"TRANSFORM","out","TOUPPER","FOR","3","1"},"migration-value");
    reject({"TRANSFORM","out","TOUPPER","FOR","1","2","0"},"migration-value");
    reject({"TRANSFORM","out","TOUPPER","FOR","1","2","AT","0"},"migration-syntax");
    reject({"TRANSFORM","out","TOUPPER","REGEX"},"migration-syntax");
}
