// SPDX-License-Identifier: Apache-2.0
#include "cmake_frontend.hpp"
#include <cassert>
#include <chrono>
using namespace cx;
using namespace cx::migration;
using namespace cx::migration::cmake;
int main() {
    const auto root=fs::temp_directory_path()/path("cx-migration-command-list-"+std::to_string(std::chrono::steady_clock::now().time_since_epoch().count()));
    assert(fs::create_directory(root));struct Cleanup{Path root;~Cleanup(){std::error_code e;fs::remove_all(root,e);}} cleanup{root};
    Options opt;opt.arg="cmake";Context ctx(root,opt);cx::migration::cmake::Project project(ctx,"Debug");
    CustomCommand def;def.at={"CMakeLists.txt",7,2};
    Strings raw={"tool","one;two","$<IF:$<CONFIG:Debug>,d1;d2,r>","", "space value","escaped\\;literal"};
    assert(evaluate_custom_argv(project,def,raw)==Strings({"tool","one;two","d1;d2","","space value","escaped\\;literal"}));
    def.expand_lists=true;
    assert(evaluate_custom_argv(project,def,raw)==Strings({"tool","one","two","d1","d2","space value","escaped;literal"}));
    assert(evaluate_custom_argv(project,def,{"tool;first",";second;;third;"})==Strings({"tool","first","second","third"}));
    auto reject=[&](const Strings& args,const string& code) {
        bool rejected=false;
        try {(void)evaluate_custom_argv(project,def,args);} catch(const internal::Failure& e) {
            assert(e.code==code);const auto& d=e.evidence.at("diagnostics").at(0);
            assert(d.at("file")==def.at.file && d.at("line")==def.at.line);rejected=true;
        }
        assert(rejected);
    };
    reject({"$<0:tool>",""},"migration-generator");
    reject(Strings(4098,"arg"),"migration-limit");
}
