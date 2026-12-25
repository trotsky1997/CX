// SPDX-License-Identifier: Apache-2.0
#include "cmake_frontend.hpp"
#include <cassert>
#include <chrono>
using namespace cx;
using namespace cx::migration;
using namespace cx::migration::cmake;
int main() {
    const auto root=fs::temp_directory_path()/path("cx-compile-shell-order-"+std::to_string(std::chrono::steady_clock::now().time_since_epoch().count()));
    assert(fs::create_directory(root));struct Cleanup{Path root;~Cleanup(){std::error_code e;fs::remove_all(root,e);}} cleanup{root};
    write(root/"main.cpp","int main(){return 0;}\n");
    Options opt;opt.arg="cmake";Location at{"CMakeLists.txt",5,1};
    auto lower=[&](Strings args){
        Context ctx(root,opt);cx::migration::cmake::Project project(ctx,"Debug");auto &sc=project.top;
        sc.put("CMAKE_CXX_STANDARD","23");sc.put("CMAKE_CXX_STANDARD_REQUIRED","ON");
        assert(project.targets(sc,"add_executable",{"probe","main.cpp"},at));
        Strings words={"probe","PRIVATE"};extend(words,args);
        assert(project.targets(sc,"target_compile_options",words,at));
        return project.lower_graph().data().at("targets").at(0).at("config").at("native").at("common");
    };
    auto relevant=[](const Json& options){
        Strings found;
        for(const auto& flag:options.at("flags").get<Strings>())
            if(flag=="-fsigned-char" || flag=="-funsigned-char") found.push_back(flag);
        return found;
    };
    const string group="SHELL:-fsigned-char -funsigned-char -fsigned-char";
    auto ordered=lower({group,group,"-funsigned-char","-funsigned-char"});
    assert(relevant(ordered)==Strings({"-fsigned-char","-funsigned-char","-fsigned-char","-funsigned-char"}));
    auto plain=lower({"-fsigned-char","-fsigned-char","-funsigned-char"});
    assert(relevant(plain)==Strings({"-fsigned-char","-funsigned-char"}));
    auto macros=lower({"SHELL:-D SWITCH=1 -D SWITCH=2 -D SWITCH=1"});
    assert(macros.at("defines")==Json::array({"SWITCH=1","SWITCH=2","SWITCH=1"}));
    try {(void)lower({"SHELL:-fsigned-char -unknown-option"});assert(false);}
    catch(const internal::Failure& e){assert(e.code=="migration-option");}
}
