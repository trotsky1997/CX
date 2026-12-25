#include <cx/model/capnp_interface_codegen.hpp>
#include <cassert>
#include <expected>
#include <fstream>
#include <iostream>
#include <string_view>

namespace iface = cx::model::capnp::interface_model;
namespace codegen = cx::model::capnp::interface_codegen;
namespace schema = cx::model::capnp::schema;

int main(int argc,char** argv) {
    assert(argc==1||argc==2);
    auto doc=iface::parse(R"(@0xaaaaaaaaaaaaaaaa;
using Other = import "remote.capnp";
interface Service {
    call @0 (items :List(Other.Row)) -> (accepted :Other.Status);
})");
    assert(doc && doc->imports.size()==1);
    assert(doc->imports[0].alias=="Other"&&doc->imports[0].path=="remote.capnp"&&doc->imports[0].location.line==2);
    assert(doc->declaration.methods[0].ordinal==0&&doc->declaration.methods[0].parameters[0].type.arguments[0].name=="Other.Row");
    assert(doc->declaration.methods[0].results[0].type.name=="Other.Status");
    assert(!codegen::generate(*doc));
    unsigned loader_calls=0;
    const auto loader=[&](std::string_view key,std::string_view containing)
        -> std::expected<schema::ImportSource,schema::Error> {
        if(key!="remote.capnp" || containing!="service.capnp")
            return std::unexpected(schema::Error{{},"unknown import source"});
        ++loader_calls;
        return schema::ImportSource{"remote.capnp",R"(@0xbbbbbbbbbbbbbbbb;
struct Row { value @0 :UInt32; }
enum Status { ok @0; rejected @1; }
)"};
    };
    auto generated=codegen::generate(*doc,"service.capnp",loader,{"sample"});
    assert(generated);
    assert(generated->find("struct CxRpc_Service_call_Request")!=std::string::npos);
    assert(generated->find("bind_call")!=std::string::npos);
    assert(generated->find("wire_schema")!=std::string::npos);
    assert(loader_calls==1);
    if(argc==2){std::ofstream out(argv[1]);out<<*generated;out.close();assert(out);}
    doc->declaration.methods[0].parameters[0].type.arguments[0].name="Other.Unknown";
    assert(!codegen::generate(*doc,"service.capnp",loader,{"sample"}));
    std::cout<<"PASS real imported interface source generator\n"
             <<"Observed generated_bytes="<<generated->size()<<" loader_calls="<<loader_calls
             <<" dotted_types=2 method_ordinal="<<doc->declaration.methods[0].ordinal
             <<" missing_loader=1 unresolved_type=1\n";
}
