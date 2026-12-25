// SPDX-License-Identifier: Apache-2.0
#include "cmake_frontend.hpp"
#include <cassert>
#include <chrono>
using namespace cx;
using namespace cx::migration;
using namespace cx::migration::cmake;
int main() {
    const auto root=fs::temp_directory_path()/path("cx-migration-json-equal-"+std::to_string(std::chrono::steady_clock::now().time_since_epoch().count()));
    assert(fs::create_directory(root));struct Cleanup{Path root;~Cleanup(){std::error_code e;fs::remove_all(root,e);}} cleanup{root};
    Options opt;opt.arg="cmake";Context ctx(root,opt);Scope sc;Location at{"CMakeLists.txt",8,3};
    auto equal=[&](const string& left,const string& right,bool wanted) {
        string_json_read(sc,{"JSON","out","ERROR_VARIABLE","err","EQUAL",left,right},at,ctx);
        assert(sc.value("out")== (wanted?"ON":"OFF") && sc.value("err")=="NOTFOUND");
    };
    equal(R"({"b":[true,null,2],"a":"x"})",R"({ "a":"x", "b":[true,null,2] })",true);
    equal(R"([1,2])",R"([2,1])",false);
    equal(R"({"x":null})",R"({})",false);
    equal("true",R"("ON")",false);
    equal("null",R"("")",false);
    equal(R"({"x":1})",R"({"x":1.0})",false);
    equal("0","-0",true);
    equal("1.0","1e0",true);
    equal("18446744073709551615","-1",false);
    equal("18446744073709551615","18446744073709551615",true);
    string_json_read(sc,{"JSON","out","ERROR_VARIABLE","err","EQUAL","{}","{"},at,ctx);
    assert(sc.value("out")=="NOTFOUND" && sc.value("err")!="NOTFOUND");
    auto reject=[&](const Strings& args,const string& code) {
        const auto prior=sc.value("out");bool rejected=false;
        try {string_json_read(sc,args,at,ctx);} catch(const internal::Failure& e) {
            assert(e.code==code);const auto& d=e.evidence.at("diagnostics").at(0);
            assert(d.at("file")==at.file && d.at("line")==at.line);rejected=true;
        }
        assert(rejected && sc.value("out")==prior);
    };
    reject({"JSON","out","EQUAL","{}"},"migration-syntax");
    reject({"JSON","out","EQUAL","{}","{}","extra"},"migration-syntax");
    reject({"JSON","out","EQUAL","{}","{"},"migration-json");
    reject({"JSON","out","EQUAL","{}",R"({"x":1,"x":2})"},"migration-json");
    string deep(41,'[');deep+="0";deep+=string(41,']');
    reject({"JSON","out","ERROR_VARIABLE","err","EQUAL","{}",deep},"migration-limit");
}
