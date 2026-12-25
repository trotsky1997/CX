// SPDX-License-Identifier: Apache-2.0
#include "cmake_frontend.hpp"
#include <cassert>
#include <chrono>
using namespace cx;
using namespace cx::migration;
using namespace cx::migration::cmake;
int main() {
    const auto root=fs::temp_directory_path()/path("cx-migration-string-json-"+std::to_string(std::chrono::steady_clock::now().time_since_epoch().count()));
    assert(fs::create_directory(root));struct Cleanup{Path root;~Cleanup(){std::error_code e;fs::remove_all(root,e);}} cleanup{root};
    Options opt;opt.arg="cmake";Context ctx(root,opt);Scope sc;Location at{"CMakeLists.txt",8,3};
    const string input=R"({"z":3,"files":["a.cpp","b.cpp"],"meta":{"flag":true,"off":false,"missing":null}})";
    auto query=[&](const Strings& a){string_json_read(sc,a,at,ctx);};
    query({"JSON","out","ERROR_VARIABLE","err","GET",input,"files","1"});
    assert(sc.value("out")=="b.cpp" && sc.value("err")=="NOTFOUND");
    query({"JSON","out","GET",input,"meta","flag"});assert(sc.value("out")=="ON");
    query({"JSON","out","GET",input,"meta","off"});assert(sc.value("out")=="OFF");
    query({"JSON","out","GET",input,"meta","missing"});assert(sc.value("out").empty());
    query({"JSON","out","GET",input,"z"});assert(sc.value("out")=="3");
    query({"JSON","out","GET",input,"files"});assert(Json::parse(sc.value("out"))==Json::array({"a.cpp","b.cpp"}));
    query({"JSON","out","TYPE",input,"meta"});assert(sc.value("out")=="OBJECT");
    query({"JSON","out","TYPE","23"});assert(sc.value("out")=="NUMBER");
    query({"JSON","out","LENGTH",input,"files"});assert(sc.value("out")=="2");
    query({"JSON","out","MEMBER",input,"1"});assert(sc.value("out")=="meta");
    query({"JSON","out","ERROR_VARIABLE","err","GET",input,"files","5"});
    assert(sc.value("out")=="files-5-NOTFOUND" && sc.value("err")!="NOTFOUND");
    query({"JSON","out","ERROR_VARIABLE","err","GET","{invalid","a"});
    assert(sc.value("out")=="NOTFOUND" && sc.value("err")!="NOTFOUND");
    query({"JSON","out","ERROR_VARIABLE","err","LENGTH",input,"z"});
    assert(sc.value("out")=="z-NOTFOUND" && sc.value("err")!="NOTFOUND");
    auto reject=[&](const Strings& args,const string& code) {
        const auto prior=sc.value("out");bool rejected=false;
        try {query(args);} catch(const internal::Failure& e) {
            assert(e.code==code);const auto& d=e.evidence.at("diagnostics").at(0);
            assert(d.at("file")==at.file && d.at("line")==at.line);rejected=true;
        }
        assert(rejected && sc.value("out")==prior);
    };
    reject({"JSON","out","GET",input,"unknown"},"migration-json");
    reject({"JSON","out","GET",input,"files","-1"},"migration-json");
    reject({"JSON","out","GET",input,"z","nested"},"migration-json");
    reject({"JSON","out","GET",R"({"x":1,"x":2})","x"},"migration-json");
    reject({"JSON","out","UNKNOWN",input},"migration-unsupported");
    reject({"JSON","out","MEMBER",input},"migration-syntax");
    string deep(41,'[');deep+="0";deep+=string(41,']');
    reject({"JSON","out","ERROR_VARIABLE","err","GET",deep},"migration-limit");
}
