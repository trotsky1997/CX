// SPDX-License-Identifier: Apache-2.0
#include "cmake_frontend.hpp"
#include <cassert>
#include <chrono>
using namespace cx;
using namespace cx::migration;
using namespace cx::migration::cmake;
int main() {
    const auto root=fs::temp_directory_path()/path("cx-cmake-path-get-"+std::to_string(std::chrono::steady_clock::now().time_since_epoch().count()));
    assert(fs::create_directory(root));struct Cleanup{Path root;~Cleanup(){std::error_code e;fs::remove_all(root,e);}} cleanup{root};
    Options opt;opt.arg="cmake";Context ctx(root,opt);cx::migration::cmake::Project project(ctx,"Debug");
    auto& sc=project.top;Location at{"CMakeLists.txt",3,1};
    auto get=[&](const string& value, const string& component, bool last=false){
        sc.put("path",value);
        Strings args={"GET","path",component};
        if(last)args.push_back("LAST_ONLY");
        args.push_back("result");
        assert(project.variables(sc,"cmake_path",args,at));
        assert(sc.value("path")==value);
        return sc.value("result");
    };
    assert(get("/dir/a.tar.gz","FILENAME")=="a.tar.gz");
    assert(get("/dir/a.tar.gz","PARENT_PATH")=="/dir");
    assert(get("/dir/a.tar.gz","RELATIVE_PART")=="dir/a.tar.gz");
    assert(get("/dir/a.tar.gz","ROOT_PATH")=="/");
    assert(get("/dir/a.tar.gz","ROOT_DIRECTORY")=="/");
    assert(get("/dir/a.tar.gz","ROOT_NAME").empty());
    assert(get("relative","ROOT_PATH").empty());
    assert(get("/","PARENT_PATH")=="/");
    assert(get("a/","FILENAME").empty());
    assert(get("a/","PARENT_PATH")=="a");
    assert(get("a/","STEM").empty());
    assert(get("a.tar.gz","EXTENSION")==".tar.gz");
    assert(get("a.tar.gz","EXTENSION",true)==".gz");
    assert(get("a.tar.gz","STEM")=="a");
    assert(get("a.tar.gz","STEM",true)=="a.tar");
    assert(get(".profile","EXTENSION").empty() && get(".profile","STEM")==".profile");
    assert(get(".some.more.ext","EXTENSION")==".more.ext" && get(".some.more.ext","STEM")==".some");
    assert(get(".some.more.ext","EXTENSION",true)==".ext" && get(".some.more.ext","STEM",true)==".some.more");
    assert(get("/a/.","EXTENSION").empty() && get("/a/.","STEM")==".");
    assert(get("/a/..","EXTENSION",true).empty() && get("/a/..","STEM",true)=="..");
    assert(get("name.","EXTENSION")=="." && get("name.","STEM")=="name");
    assert(get("","FILENAME").empty());
    for(const Strings invalid : {Strings{"GET","missing","STEM","result"},Strings{"GET","path","FILENAME","LAST_ONLY","result"},Strings{"GET","path","EXTENSION","EXTRA","result"},Strings{"GET","path","UNKNOWN","result"}}){
        try{(void)project.variables(sc,"cmake_path",invalid,at);assert(false);}
        catch(const internal::Failure& e){assert(e.code=="migration-path");}
    }
}
