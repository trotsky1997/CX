// SPDX-License-Identifier: Apache-2.0
#include <iostream>
#include <sstream>
#include <stdexcept>
#include <string>
#include <string_view>
import cx.test;
namespace {
using namespace cx::test;
void passing(Context& c) {
    std::cout<<"pass <stdout&>\n";
    std::cerr<<"pass <stderr&>\n";
    std::clog<<"pass clog!";
    c.check(6*7==42,"actual pass");
}
void failing(Context& c) {
    std::cout<<"fail <stdout&>";
    std::cerr<<"fail <stderr&>";
    c.check(false,"observed failure");
}
void skipping(Context& c) {
    std::cout<<"skip <stdout&>";
    std::clog<<"skip clog!";
    c.skip("ordinary skip");
}
Registry fixtures() {
    Registry registry;
    if(!registry.add_function("xml","pass",passing) ||
       !registry.add_function("xml","fail",failing) ||
       !registry.add_function("xml","skip",skipping))
        throw std::runtime_error("fixture registration failed");
    return registry;
}
int unit() {
    auto registry=fixtures();
    auto* original_out=std::cout.rdbuf();
    auto* original_err=std::cerr.rdbuf();
    auto* original_clog=std::clog.rdbuf();
    for (std::string format:{"junit","junit-suites"}) {
        char program[]="fixture";
        char flag[]="--format";
        char* argv[]={program,flag,format.data()};
        std::ostringstream out,err;
        const auto code=run_main(registry,3,argv,out,err);
        const auto text=out.str();
        if(code!=1 || !err.str().empty() ||
           !text.starts_with("<?xml") || text.find("<system-out>pass &lt;stdout&amp;&gt;")==std::string::npos ||
           text.find("<system-err>pass &lt;stderr&amp;&gt;")==std::string::npos ||
           text.find("pass clog!") == std::string::npos ||
           std::cout.rdbuf()!=original_out || std::cerr.rdbuf()!=original_err || std::clog.rdbuf()!=original_clog)
            return 3;
    }
    std::cout<<"actual in-process runner XML default stream capture and caller buffer restoration\n";
    return 0;
}
}
int main(int argc,char** argv) {
    if(argc==2 && std::string_view(argv[1])=="--fixture-unit") return unit();
    if(argc>1 && std::string_view(argv[1])=="--fixture-xml") {
        auto registry=fixtures();
        return run_main(registry,argc-1,argv+1,std::cout,std::cerr);
    }
    Registry tests;
    if(!tests.add_function("xml","pass",passing))return 2;
    return run_main(tests,argc,argv,std::cout,std::cerr);
}
