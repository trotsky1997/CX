// SPDX-License-Identifier: Apache-2.0
#include "cmake_frontend.hpp"
#include <cassert>
#include <chrono>
using namespace cx;
using namespace cx::migration;
using namespace cx::migration::cmake;
int main() {
    const auto root=fs::temp_directory_path()/path("cx-migration-inline-config-"+std::to_string(std::chrono::steady_clock::now().time_since_epoch().count()));
    assert(fs::create_directory(root));
    struct Cleanup{Path root;~Cleanup(){std::error_code e;fs::remove_all(root,e);}} cleanup{root};
    Options opt;opt.arg="cmake";Context ctx(root,opt);
    Scope scope;scope.dir=root;scope.binary=root/"cx-generated/Debug";
    scope.put("VALUE","42");scope.put("ON_FLAG","ON");scope.put("QUOTE","a\"b");
    const Location at{"CMakeLists.txt",8,3};
    auto configure=[&](const Strings& args){configure_inline_file(ctx,scope,args,at);};
    configure({"CONFIGURE","OUTPUT","config.hpp","CONTENT","#cmakedefine01 ON_FLAG\n#define VALUE @VALUE@","NEWLINE_STYLE","LF"});
    assert(ctx.generated.at("cx-generated/Debug/config.hpp")=="#define ON_FLAG 1\n#define VALUE 42\n");
    configure({"CONFIGURE","CONTENT","@VALUE@:${VALUE}","OUTPUT","raw.txt"});
    assert(ctx.generated.at("cx-generated/Debug/raw.txt")=="42:42");
    configure({"CONFIGURE","OUTPUT","quoted.txt","CONTENT","@QUOTE@:${VALUE}","@ONLY","ESCAPE_QUOTES","NEWLINE_STYLE","CRLF"});
    assert(ctx.generated.at("cx-generated/Debug/quoted.txt")=="a\\\"b:${VALUE}\r\n");
    configure({"CONFIGURE","OUTPUT","empty.txt","CONTENT",""});
    assert(ctx.generated.at("cx-generated/Debug/empty.txt")=="");
    auto reject=[&](const Strings& args,const string& code){
        bool rejected=false;
        try {configure(args);} catch(const internal::Failure& e) {
            assert(e.code==code);const auto& d=e.evidence.at("diagnostics").at(0);
            assert(d.at("file")==at.file && d.at("line")==at.line);rejected=true;
        }
        assert(rejected);
    };
    reject({"CONFIGURE","OUTPUT","bad"},"migration-syntax");
    reject({"CONFIGURE","OUTPUT","bad","OUTPUT","again","CONTENT","x"},"migration-syntax");
    reject({"CONFIGURE","OUTPUT","bad","CONTENT","x","NEWLINE_STYLE","unknown"},"migration-syntax");
    reject({"CONFIGURE","OUTPUT","$<CONFIG>.hpp","CONTENT","x"},"migration-unsupported");
    reject({"CONFIGURE","OUTPUT","bad","CONTENT","$<CONFIG>"},"migration-unsupported");
    reject({"CONFIGURE","OUTPUT","../../outside","CONTENT","x"},"migration-path");
    assert(ctx.generated.size()==4 && !fs::exists(root/"cx-generated") && !fs::exists(root/"outside"));
}
