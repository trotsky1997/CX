// SPDX-License-Identifier: Apache-2.0
#include "cmake_frontend.hpp"
#include <cassert>
#include <chrono>
using namespace cx;
using namespace cx::migration;
using namespace cx::migration::cmake;
int main() {
    const auto root=fs::temp_directory_path()/path("cx-migration-copy-file-"+std::to_string(std::chrono::steady_clock::now().time_since_epoch().count()));
    assert(fs::create_directory(root));struct Cleanup{Path root;~Cleanup(){std::error_code e;fs::remove_all(root,e);}} cleanup{root};
    const string raw("@VALUE@\r\n\0x",12);
    write(root/"input.txt",raw);write(root/"replacement.txt","new\r\n");write(root/"invalid.txt",string(1,char(0xff)));
    assert(fs::create_directory(root/"input-dir"));
    Options opt;opt.arg="cmake";Context ctx(root,opt);
    cx::migration::cmake::Project project(ctx,"Debug");auto &scope=project.top;
    const Location at{"CMakeLists.txt",9,2};
    const auto output=u8(scope.binary/"material.txt"); const string key="cx-generated/Debug/material.txt";
    auto copy=[&](Strings args){assert(project.files(scope,"file",args,at));};
    copy({"COPY_FILE","input.txt",output,"RESULT","status"});
    assert(scope.value("status")=="0" && ctx.generated.at(key)==raw);
    assert(ctx.sources.contains("input.txt"));
    copy({"COPY_FILE","input.txt",output,"ONLY_IF_DIFFERENT","RESULT","status"});
    assert(scope.value("status")=="0" && ctx.generated.size()==1 && ctx.generated.at(key)==raw);
    copy({"COPY_FILE","replacement.txt",output,"ONLY_IF_DIFFERENT","RESULT","status"});
    assert(scope.value("status")=="0" && ctx.generated.at(key)=="new\r\n");
    copy({"COPY_FILE",output,u8(scope.binary/"next.txt")});
    assert(ctx.generated.at("cx-generated/Debug/next.txt")=="new\r\n");
    copy({"COPY_FILE","missing.txt",output,"RESULT","status"});
    assert(scope.value("status")!="0" && ctx.generated.at(key)=="new\r\n");
    copy({"COPY_FILE","input-dir",output,"RESULT","status"});
    assert(scope.value("status")=="cannot copy a directory");
    ctx.make_directory(scope.binary/"folder",at);
    copy({"COPY_FILE","input.txt",u8(scope.binary/"folder"),"RESULT","status"});
    assert(scope.value("status")=="cannot copy to a directory");
    auto reject=[&](Strings args,const string& code) {
        try {copy(args);} catch(const internal::Failure& e) {assert(e.code==code);return;}
        assert(false);
    };
    reject({"COPY_FILE","input.txt","outside.txt","RESULT","status"},"migration-side-effect");
    reject({"COPY_FILE","invalid.txt",output,"RESULT","status"},"migration-file-copy");
    reject({"COPY_FILE","input.txt",output,"INPUT_MAY_BE_RECENT"},"migration-syntax");
    reject({"COPY_FILE","input.txt",output,"RESULT"},"migration-syntax");
    assert(ctx.generated.at(key)=="new\r\n" && read(root/"input.txt")==raw);
    assert(!fs::exists(root/"outside.txt") && !fs::exists(root/"cx-generated"));
}
