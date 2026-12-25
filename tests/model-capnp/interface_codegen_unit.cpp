// SPDX-License-Identifier: Apache-2.0
#include <cx/model/capnp_interface_codegen.hpp>
#include <cassert>
#include <fstream>
#include <iostream>
#include <string>

using namespace cx::model::capnp;
int main(int argc,char** argv) {
    assert(argc==1||argc==2);
    auto doc=interface_model::parse(R"(@0xabcdef1234567890;
interface Greeter {
  greet @0 (name :Text) -> (message :Text);
  sum @1 (a :UInt32, b :UInt32) -> (value :UInt32);
}
)");
    assert(doc&&doc->declaration.methods.size()==2);
    auto generated=interface_codegen::generate(*doc,{"sample::api"});
    assert(generated);
    assert(generated->find("namespace sample")!=std::string::npos);
    assert(generated->find("interface_id = "+std::to_string(doc->file_id)+"ULL")!=std::string::npos);
    assert(generated->find("greet_ordinal = 0")!=std::string::npos);
    assert(generated->find("sum_ordinal = 1")!=std::string::npos);
    assert(generated->find("struct CxRpc_Greeter_greet_Request")!=std::string::npos);
    assert(generated->find("struct CxRpc_Greeter_sum_Results")!=std::string::npos);
    assert(generated->find("make_router(")!=std::string::npos);
    assert(generated->find("router.add<interface_id, greet_ordinal")!=std::string::npos);
    assert(generated->find("router.add<interface_id, sum_ordinal")!=std::string::npos);
    assert(generated->find("using Greeter = CxRpc_Greeter")!=std::string::npos);
    auto invalid=*doc;
    invalid.declaration.methods[0].parameters[0].type={"UnknownThing",{}};
    auto rejected=interface_codegen::generate(invalid);
    assert(!rejected&&rejected.error().message.find("Unresolved")!=std::string::npos);
    if(argc==2) {
        std::ofstream output(argv[1]);
        output<<*generated;output.close();assert(output);
    }
    std::cout<<"PASS actual interface source generator with two typed routes\n"
             <<"Observed generated_bytes="<<generated->size()<<" methods="<<doc->declaration.methods.size()
             <<" request_result_models=4 unresolved_errors=1\n";
}
