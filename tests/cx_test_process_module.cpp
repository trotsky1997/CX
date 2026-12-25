// SPDX-License-Identifier: Apache-2.0
#include <iostream>
#include <string_view>
#include <filesystem>
#include <cassert>
import cx.test.process;

int main(int argc,char** argv) {
    if(argc==2 && std::string_view(argv[1])=="--fixture-child"){
        std::cout<<"actual child";
        std::cerr<<"child stderr";
        return 7;
    }
    using namespace cx::test;
    const auto executable=cx::Text::from_utf8(std::filesystem::absolute(argv[0]).string());
    auto child=cx::Text::from_utf8("--fixture-child");
    assert(executable && child);
    cx::app::ProcessCommand command;
    command.executable=*executable; command.argv.push_back(*child);
    Registry tests;
    for(const std::string_view mode:{"passes","mismatch"}){
        assert(tests.add_function("module-process",mode,[&,mode](Context& c){
            auto result=capture_process(command);
            c.require(result.has_value(),"actual module adapter captured child");
            std::cout<<"child-exit:"<<result->status.value<<";stdout-bytes:"<<result->stdout_bytes.size()
                     <<";stderr-bytes:"<<result->stderr_bytes.size()<<";";
            const auto expected=ProcessExpectation{7,mode=="passes"?"actual child":"wrong output","child stderr"};
            const bool passed=check_process(c,result,expected,SourceLocation{"process-module.cpp","body",42,3});
            assert(passed==(mode=="passes"));
        }));
    }
    return run_main(tests,argc,argv,std::cout,std::cerr);
}
