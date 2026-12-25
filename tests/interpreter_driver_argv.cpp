// SPDX-License-Identifier: Apache-2.0
#include "../src/interpreter_run.hpp"
#include <cassert>
#include <iostream>
int main(int argc,char** argv){
    using namespace cx;
    Options options;options.json=true;
    InterpreterRunRequest request;request.entry="answer";request.source=argc>1?argv[1]:"input.cpp";
    request.entry_arguments={"i32:6","i32:7"};
    const auto args=interpreter_run_command(options,request,"cxc").arguments;
    assert(args.front()=="interpret" && args.back()==u8(request.source));
    assert(std::count(args.begin(),args.end(),"--arg")==2);
    if(argc>1) std::cout<<Json(args).dump()<<'\n';
}
