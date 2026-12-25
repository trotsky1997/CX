// SPDX-License-Identifier: Apache-2.0
#include "cmake_frontend.hpp"
#include <cassert>
#include <chrono>
using namespace cx;
using namespace cx::migration;
using namespace cx::migration::cmake;
int main() {
    const auto root=fs::temp_directory_path()/path("cx-cmake-path-"+std::to_string(std::chrono::steady_clock::now().time_since_epoch().count()));
    assert(fs::create_directory(root));struct Cleanup{Path root;~Cleanup(){std::error_code e;fs::remove_all(root,e);}} cleanup{root};
    Options opt;opt.arg="cmake";Context ctx(root,opt);cx::migration::cmake::Project project(ctx,"Debug");
    auto& sc=project.top;Location at{"CMakeLists.txt",3,1};
    auto call=[&](Strings args){assert(project.variables(sc,"cmake_path",args,at));};
    sc.put("path","source");
    call({"APPEND","path","dir","..","modern.cpp","OUTPUT_VARIABLE","joined"});
    assert(sc.value("path")=="source" && sc.value("joined")=="source/dir/../modern.cpp");
    call({"NORMAL_PATH","joined","OUTPUT_VARIABLE","normal"});
    assert(sc.value("joined")=="source/dir/../modern.cpp" && sc.value("normal")=="source/modern.cpp");
    call({"APPEND","path","sub","with space.cpp"});assert(sc.value("path")=="source/sub/with space.cpp");
    call({"APPEND","path","/reset","leaf"});assert(sc.value("path")=="/reset/leaf");
    call({"APPEND","path",""});assert(sc.value("path")=="/reset/leaf/");
    call({"NORMAL_PATH","path"});assert(sc.value("path")=="/reset/leaf/");
    sc.put("empty","");
    call({"APPEND","empty","leaf"});assert(sc.value("empty")=="leaf");
    call({"APPEND","empty"});assert(sc.value("empty")=="leaf");
    sc.put("relative_input","src/dir/part.cpp");
    call({"RELATIVE_PATH","relative_input","BASE_DIRECTORY","src","OUTPUT_VARIABLE","relative_out"});
    assert(sc.value("relative_input")=="src/dir/part.cpp"&&sc.value("relative_out")=="dir/part.cpp");
    call({"RELATIVE_PATH","relative_input","BASE_DIRECTORY","src/dir"});
    assert(sc.value("relative_input")=="part.cpp");
    sc.put("relative_input","src/one.cpp");
    call({"RELATIVE_PATH","relative_input","BASE_DIRECTORY","src/other","OUTPUT_VARIABLE","relative_out"});
    assert(sc.value("relative_out")=="../one.cpp");
    sc.put("relative_input","same");
    call({"RELATIVE_PATH","relative_input","BASE_DIRECTORY","same","OUTPUT_VARIABLE","relative_out"});
    assert(sc.value("relative_out")==".");
    sc.put("relative_input",u8(root/"part.cpp"));
    call({"RELATIVE_PATH","relative_input","OUTPUT_VARIABLE","relative_out"});
    assert(sc.value("relative_out")=="part.cpp");
    sc.put("relative_input","relative");
    call({"RELATIVE_PATH","relative_input","BASE_DIRECTORY","/absolute","OUTPUT_VARIABLE","relative_out"});
    assert(sc.value("relative_out").empty());
    for(const Strings invalid : {Strings{"APPEND","missing","leaf"},Strings{"APPEND","path","C:/host"},Strings{"APPEND","path","//server/share"},Strings{"APPEND","path","one;two"},Strings{"APPEND","path","leaf","OUTPUT_VARIABLE"},Strings{"NORMAL_PATH","path","surplus"},Strings{"RELATIVE_PATH","path","BASE_DIRECTORY"},Strings{"RELATIVE_PATH","path","BASE_DIRECTORY","C:/host"}}){
        try{call(invalid);assert(false);}catch(const internal::Failure& e){assert(e.code=="migration-path");}
    }
    assert(sc.value("path")=="/reset/leaf/" && !sc.vars.contains("missing"));
}
