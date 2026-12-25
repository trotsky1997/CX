// SPDX-License-Identifier: Apache-2.0
#include "cmake_frontend.hpp"
#include <cassert>
#include <chrono>
using namespace cx;
using namespace cx::migration;
using namespace cx::migration::cmake;
int main() {
    const auto root=fs::temp_directory_path()/path("cx-migration-file-generate-"+std::to_string(std::chrono::steady_clock::now().time_since_epoch().count()));
    assert(fs::create_directory(root));struct Cleanup{Path root;~Cleanup(){std::error_code e;fs::remove_all(root,e);}} cleanup{root};
    write(root/"input.txt","profile=$<CONFIG>\r\n@LITERAL@");
    write(root/"main.cpp","int main(){return 0;}\n");
    Options opt;opt.arg="cmake";Context ctx(root,opt);Location at{"CMakeLists.txt",9,2};
    cx::migration::cmake::Project project(ctx,"Debug");auto& sc=project.top;
    auto add=[&](Strings args){assert(project.files(sc,"file",args,at));};
    add({"GENERATE","OUTPUT","value-$<CONFIG>.txt","INPUT","input.txt","NO_SOURCE_PERMISSIONS","NEWLINE_STYLE","CRLF"});
    add({"GENERATE","OUTPUT","late.txt","CONTENT","found=$<TARGET_EXISTS:probe>","CONDITION","$<TARGET_EXISTS:probe>"});
    add({"GENERATE","OUTPUT","skipped.txt","CONTENT","never","CONDITION","0"});
    add({"GENERATE","OUTPUT","empty.txt","CONTENT","","NEWLINE_STYLE","LF"});
    assert(ctx.generated.empty() && ctx.sources.empty() && project.deferred_files.size()==4);
    assert(project.targets(sc,"add_executable",{"probe","main.cpp"},at));
    project.generate_deferred_files();
    assert(project.deferred_files.empty() && ctx.generated.size()==3);
    assert(ctx.generated.at("cx-generated/Debug/value-Debug.txt")=="profile=Debug\r\n@LITERAL@\r\n");
    assert(ctx.generated.at("cx-generated/Debug/late.txt")=="found=1");
    assert(ctx.generated.at("cx-generated/Debug/empty.txt")=="");
    assert(ctx.sources.contains("input.txt") && !ctx.generated.contains("cx-generated/Debug/skipped.txt"));
    auto reject=[&](Strings args,const string& code,bool deferred) {
        Context isolated(root,opt);cx::migration::cmake::Project bad(isolated,"Debug");
        try {
            assert(bad.files(bad.top,"file",args,at));
            if (deferred) bad.generate_deferred_files();
        } catch(const internal::Failure& e) {assert(e.code==code);return;}
        assert(false);
    };
    reject({"GENERATE","OUTPUT","x","CONTENT","yes","INPUT","input.txt"},"migration-syntax",false);
    reject({"GENERATE","OUTPUT","x","CONTENT","yes","CONDITION","ON"},"migration-generator",true);
    reject({"GENERATE","OUTPUT","../../outside","CONTENT","yes"},"migration-path",true);
    reject({"GENERATE","OUTPUT","x","CONTENT","$<COMPILE_LANGUAGE:CXX>"},"migration-generator",true);
    reject({"GENERATE","OUTPUT","x","CONTENT","yes","TARGET","probe"},"migration-syntax",false);
    Context collision(root,opt);cx::migration::cmake::Project duplicate(collision,"Debug");
    for(int i=0;i<2;++i) assert(duplicate.files(duplicate.top,"file",{"GENERATE","OUTPUT","same.txt","CONTENT","same"},at));
    try {duplicate.generate_deferred_files();assert(false);}
    catch(const internal::Failure& e){assert(e.code=="migration-generator");}
    assert(!fs::exists(root/"cx-generated") && !fs::exists(root/"outside"));
}
