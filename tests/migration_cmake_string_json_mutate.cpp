// SPDX-License-Identifier: Apache-2.0
#include "cmake_frontend.hpp"
#include <cassert>
#include <chrono>
using namespace cx;
using namespace cx::migration;
using namespace cx::migration::cmake;
int main() {
    const auto root=fs::temp_directory_path()/path("cx-migration-json-mutate-"+std::to_string(std::chrono::steady_clock::now().time_since_epoch().count()));
    assert(fs::create_directory(root));struct Cleanup{Path root;~Cleanup(){std::error_code e;fs::remove_all(root,e);}} cleanup{root};
    Options opt;opt.arg="cmake";Context ctx(root,opt);Scope sc;Location at{"CMakeLists.txt",8,3};
    auto query=[&](const Strings& a){string_json_read(sc,a,at,ctx);};
    const string input=R"({"files":["main.cpp","debug.cpp"],"mode":false,"obsolete":true})";
    sc.put("input",input);
    query({"JSON","out","ERROR_VARIABLE","err","SET",input,"files","1",R"("release.cpp")"});
    assert(Json::parse(sc.value("out")).at("files")==Json::array({"main.cpp","release.cpp"}) && sc.value("err")=="NOTFOUND");
    query({"JSON","out","SET",sc.value("out"),"files","77",R"("shared.cpp")"});
    assert(Json::parse(sc.value("out")).at("files")==Json::array({"main.cpp","release.cpp","shared.cpp"}));
    query({"JSON","out","SET",sc.value("out"),"mode","true"});
    assert(Json::parse(sc.value("out")).at("mode")==true);
    query({"JSON","out","SET",sc.value("out"),"value",R"({"count":3})"});
    assert(Json::parse(sc.value("out")).at("value").at("count")==3);
    query({"JSON","out","REMOVE",sc.value("out"),"files","1"});
    assert(Json::parse(sc.value("out")).at("files")==Json::array({"main.cpp","shared.cpp"}));
    query({"JSON","out","REMOVE",sc.value("out"),"obsolete"});
    assert(!Json::parse(sc.value("out")).contains("obsolete"));
    const auto before=Json::parse(sc.value("out"));
    query({"JSON","out","REMOVE",sc.value("out"),"nonexistent"});
    assert(Json::parse(sc.value("out"))==before && sc.value("input")==input);
    query({"JSON","out","ERROR_VARIABLE","err","REMOVE",input,"files","9"});
    assert(sc.value("out")=="files-9-NOTFOUND" && sc.value("err")!="NOTFOUND");
    query({"JSON","out","ERROR_VARIABLE","err","SET",input,"value","{"});
    assert(sc.value("out")=="NOTFOUND" && sc.value("err")!="NOTFOUND");
    auto reject=[&](const Strings& args,const string& code) {
        const auto prior=sc.value("out");bool rejected=false;
        try {query(args);} catch(const internal::Failure& e) {
            assert(e.code==code);const auto& d=e.evidence.at("diagnostics").at(0);
            assert(d.at("file")==at.file && d.at("line")==at.line);rejected=true;
        }
        assert(rejected && sc.value("out")==prior);
    };
    reject({"JSON","out","REMOVE",input},"migration-syntax");
    reject({"JSON","out","SET",input,"files"},"migration-syntax");
    reject({"JSON","out","SET",input,"files","-1","4"},"migration-json");
    reject({"JSON","out","REMOVE",input,"mode","0"},"migration-json");
    reject({"JSON","out","SET",input,"mode","0","4"},"migration-json");
    reject({"JSON","out","SET",input,"value",R"({"x":1,"x":2})"},"migration-json");
    string deep(40,'[');deep+="0";deep+=string(40,']');
    reject({"JSON","out","ERROR_VARIABLE","err","SET","{}","nested",deep},"migration-limit");
}
