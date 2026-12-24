// SPDX-License-Identifier: Apache-2.0
#include "capnp_module_codegen.hpp"
#include <cctype>
#include <sstream>
namespace cx::model::capnp::schema {
std::expected<std::string, Error> generate_module_cpp(const Document& document,ModuleCodegenOptions options) {
    bool start=true;
    for(char raw:options.module_name){
        const auto c=static_cast<unsigned char>(raw);
        if(c=='.'){if(start)return std::unexpected(Error{{},"invalid module name"});start=true;continue;}
        if(start?!(std::isalpha(c)||c=='_'):!(std::isalnum(c)||c=='_'))
            return std::unexpected(Error{{},"invalid module name"});
        start=false;
    }
    if(start)return std::unexpected(Error{{},"empty module name component"});
    auto generated=options.mode==ModuleCodegenMode::bound
        ? generate_bound_cpp(document,options.cpp_namespace,options.bound_options)
        : generate_cpp(document,options.cpp_namespace);
    if(!generated)return std::unexpected(generated.error());
    // Header prelude belongs to the global module fragment. Only the generated
    // declaration body is exported; include directives never appear in it.
    std::istringstream lines(*generated);
    std::string line,prelude,body;
    bool declarations=false;
    while(std::getline(lines,line)){
        if(!declarations && line.starts_with("#include")){prelude+=line+"\n";continue;}
        if(!declarations && (line.empty()||line.starts_with("//")||line=="#pragma once"))continue;
        declarations=true;body+=line+"\n";
    }
    return "module;\n"+prelude+"\nexport module "+std::string(options.module_name)+";\n\nexport {\n"+body+"}\n";
}
}
