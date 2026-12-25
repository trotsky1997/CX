// SPDX-License-Identifier: Apache-2.0
#include "cmake_frontend.hpp"
#include <cassert>
#include <chrono>
using namespace cx;
using namespace cx::migration;
using namespace cx::migration::cmake;
int main() {
    const auto root=fs::temp_directory_path()/path("cx-parse-argv-"+std::to_string(std::chrono::steady_clock::now().time_since_epoch().count()));
    assert(fs::create_directory(root));struct Cleanup{Path root;~Cleanup(){std::error_code e;fs::remove_all(root,e);}} cleanup{root};
    Options opt;opt.arg="cmake";Context ctx(root,opt);cx::migration::cmake::Project project(ctx,"Debug");
    auto& sc=project.top;Location at{"CMakeLists.txt",3,1};
    auto call=[&](Strings args){assert(project.variables(sc,"cmake_parse_arguments",args,at));};
    Strings argv={"ignored","stray;value","FLAG","ONE","literal;value","MANY","first;second","tail","END"};
    sc.put("ARGC",std::to_string(argv.size()));for(size_t i=0;i<argv.size();++i)sc.put("ARGV"+std::to_string(i),argv[i]);
    call({"PARSE_ARGV","1","arg","FLAG;END","ONE","MANY"});
    assert(sc.value("arg_FLAG")=="TRUE" && sc.value("arg_END")=="TRUE");
    assert(sc.value("arg_ONE")=="literal;value");
    assert(sc.value("arg_MANY")=="first\\;second;tail");
    assert(list(sc.value("arg_MANY"))==Strings({"first;second","tail"}));
    assert(sc.value("arg_UNPARSED_ARGUMENTS")=="stray\\;value");
    assert(list(sc.value("arg_UNPARSED_ARGUMENTS"))==Strings{"stray;value"});
    assert(!sc.vars.contains("arg_KEYWORDS_MISSING_VALUES"));
    call({"plain","FLAG","ONE","MANY","FLAG;MANY;first;second","tail"});
    assert(sc.value("plain_FLAG")=="TRUE" && sc.value("plain_MANY")=="first;second;tail");
    assert(!sc.vars.contains("plain_ONE"));
    try{call({"PARSE_ARGV","0","arg","FLAG","ONE","MANY","EXTRA"});assert(false);}
    catch(const internal::Failure& e){assert(e.code=="migration-syntax");}
    sc.vars.erase("ARGV6");
    try{call({"PARSE_ARGV","0","arg","FLAG","ONE","MANY"});assert(false);}
    catch(const internal::Failure& e){assert(e.code=="migration-syntax");}
    sc.vars.erase("ARGC");
    try{call({"PARSE_ARGV","0","arg","FLAG","ONE","MANY"});assert(false);}
    catch(const internal::Failure& e){assert(e.code=="migration-syntax");}
}
