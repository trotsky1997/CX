// SPDX-License-Identifier: Apache-2.0
#include "cmake_frontend.hpp"
#include <cassert>
#include <chrono>
using namespace cx;
using namespace cx::migration;
using namespace cx::migration::cmake;
int main() {
    const auto root=fs::temp_directory_path()/path("cx-migration-list-sort-"+std::to_string(std::chrono::steady_clock::now().time_since_epoch().count()));
    assert(fs::create_directory(root));
    struct Cleanup{Path root;~Cleanup(){std::error_code e;fs::remove_all(root,e);}} cleanup{root};
    Options opt;opt.arg="cmake";Context ctx(root,opt);Scope sc; Location at{"CMakeLists.txt",8,3};
    auto sort=[&](const Strings& args){list_sort(sc,args,at,ctx);};
    sc.put("items","c;B;a;;d");sort({"SORT","items"});
    assert(sc.value("items")==";B;a;c;d");
    sc.put("items","z/Alpha.cpp;a/beta.cpp;m/Gamma.cpp");
    sort({"SORT","items","COMPARE","FILE_BASENAME","CASE","INSENSITIVE","ORDER","DESCENDING"});
    assert(sc.value("items")=="m/Gamma.cpp;a/beta.cpp;z/Alpha.cpp");
    sort({"SORT","items","ORDER","ASCENDING","COMPARE","STRING","CASE","SENSITIVE"});
    assert(sc.value("items")=="a/beta.cpp;m/Gamma.cpp;z/Alpha.cpp");
    sc.put("items","c;B;a");sort({"SORT","items","CASE","INSENSITIVE"});
    assert(sc.value("items")=="a;B;c");
    sort({"SORT","missing","ORDER","DESCENDING"});assert(!sc.vars.contains("missing"));
    auto reject=[&](const Strings& args,const string& code){
        auto prior=sc.value("items");bool rejected=false;
        try {sort(args);} catch(const internal::Failure& e) {
            assert(e.code==code);const auto& d=e.evidence.at("diagnostics").at(0);
            assert(d.at("file")==at.file && d.at("line")==at.line);rejected=true;
        }
        assert(rejected && sc.value("items")==prior);
    };
    reject({"SORT","items","CASE"},"migration-syntax");
    reject({"SORT","items","ORDER","ASCENDING","ORDER","DESCENDING"},"migration-syntax");
    sc.put("items","10.0;1.1;2.1;8.0;2.0;3.1");
    sort({"SORT","items","COMPARE","NATURAL"});assert(sc.value("items")=="1.1;2.0;2.1;3.1;8.0;10.0");
    sc.put("items","File10;file2;File0;file1;file184467440737095516160;file18446744073709551616");
    sort({"SORT","items","COMPARE","NATURAL","CASE","INSENSITIVE","ORDER","DESCENDING"});
    assert(sc.value("items")=="file184467440737095516160;file18446744073709551616;File10;file2;file1;File0");
    sc.put("items","x01;x2");reject({"SORT","items","COMPARE","NATURAL"},"migration-unsupported");
    reject({"SORT","items","CASE","Unknown"},"migration-unsupported");
}
