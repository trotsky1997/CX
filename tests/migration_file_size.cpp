// SPDX-License-Identifier: Apache-2.0
#include "cmake_frontend.hpp"
#include <cassert>
#include <chrono>
using namespace cx;
using namespace cx::migration;
using namespace cx::migration::cmake;
int main() {
    const auto root=fs::temp_directory_path()/path("cx-migration-file-size-"+std::to_string(std::chrono::steady_clock::now().time_since_epoch().count()));
    assert(fs::create_directory(root));struct Cleanup{Path root;~Cleanup(){std::error_code e;fs::remove_all(root,e);}} cleanup{root};
    const string raw{"a\r\n\0b",5};write(root/"raw.bin",raw);write(root/"empty.bin","");
    assert(fs::create_directory(root/"directory"));
    Options opt;opt.arg="cmake";Context ctx(root,opt);cx::migration::cmake::Project project(ctx,"Debug");
    auto& sc=project.top;Location at{"CMakeLists.txt",5,1};
    assert(project.files(sc,"file",{"SIZE","raw.bin","length"},at));
    assert(sc.value("length")=="5" && ctx.sources.contains("raw.bin"));
    assert(project.files(sc,"file",{"SIZE",u8(root/"empty.bin"),"length"},at));
    assert(sc.value("length")=="0" && ctx.sources.contains("empty.bin"));
    const auto output=u8(sc.binary/"virtual.bin");
    assert(project.files(sc,"file",{"WRITE",output,raw},at));
    assert(project.files(sc,"file",{"SIZE",output,"length"},at));
    assert(sc.value("length")=="5" && !ctx.sources.contains("cx-generated/Debug/virtual.bin"));
    assert(!fs::exists(root/"cx-generated"));
    for(const Strings invalid : {Strings{"SIZE","absent.bin","length"},Strings{"SIZE","directory","length"}}){
        try{(void)project.files(sc,"file",invalid,at);assert(false);}
        catch(const internal::Failure& e){assert(e.code=="migration-missing");}
    }
    try{(void)project.files(sc,"file",{"SIZE","../outside","length"},at);assert(false);}
    catch(const internal::Failure& e){assert(e.code=="migration-path");}
    try{(void)project.files(sc,"file",{"SIZE","raw.bin","length","EXTRA"},at);assert(false);}
    catch(const internal::Failure& e){assert(e.code=="migration-syntax");}
    assert(sc.value("length")=="5");
}
