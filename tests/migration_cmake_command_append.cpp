// SPDX-License-Identifier: Apache-2.0
#include "cmake_frontend.hpp"
#include <cassert>
#include <chrono>
using namespace cx;
using namespace cx::migration;
using namespace cx::migration::cmake;
int main() {
    const auto root=fs::temp_directory_path()/path("cx-cmake-append-"+std::to_string(std::chrono::steady_clock::now().time_since_epoch().count()));
    assert(fs::create_directory(root));struct Cleanup{Path root;~Cleanup(){std::error_code e;fs::remove_all(root,e);}} cleanup{root};
    Options opt;opt.arg="cmake";Context ctx(root,opt);
    cx::migration::cmake::Project project(ctx,"Debug");auto& sc=project.top;
    const Location first{"CMakeLists.txt",5,1}, later{"CMakeLists.txt",10,1};
    assert(project.custom_command(sc,"add_custom_command",{"OUTPUT","generated.cpp","BYPRODUCTS","side.txt",
        "COMMAND","python3","first","DEPENDS","a.txt","VERBATIM","COMMAND_EXPAND_LISTS"},first));
    auto reject=[&](Strings args,const char* message) {
        try {(void)project.custom_command(sc,"add_custom_command",args,later);}
        catch(const internal::Failure& e) {assert(string(e.what()).find(message)!=string::npos);return;}
        assert(false);
    };
    reject({"OUTPUT","missing.cpp","APPEND","COMMAND","python3","second"},"existing custom command");
    reject({"OUTPUT","side.txt","APPEND","COMMAND","python3","second"},"first OUTPUT");
    reject({"OUTPUT","generated.cpp","APPEND","VERBATIM","COMMAND","python3","second"},"initial native generator options");
    reject({"OUTPUT","generated.cpp","APPEND","DEPFILE","unused.d","COMMAND","python3","second"},"initial native generator options");
    reject({"OUTPUT","generated.cpp","APPEND","COMMAND_EXPAND_LISTS","COMMAND","python3","second"},"initial native generator options");
    assert(project.custom.size()==1 && project.custom.begin()->second.commands.size()==1);
    assert(project.custom_command(sc,"add_custom_command",{"OUTPUT","generated.cpp","APPEND",
        "COMMAND","python3","second","DEPENDS","b.txt"},later));
    assert(project.custom_command(sc,"add_custom_command",{"OUTPUT","generated.cpp","APPEND","DEPENDS","c.txt"},later));
    const auto& row=project.custom.begin()->second;
    assert(row.commands==std::vector<Strings>({{"python3","first"},{"python3","second"}}));
    assert(row.command_origins.size()==2 && row.command_origins[0].line==5 && row.command_origins[1].line==10);
    assert(row.outputs.size()==2 && row.depends.size()==3 && row.depends[2].value=="c.txt");
    assert(row.verbatim && row.expand_lists && row.depfile.empty());
}
