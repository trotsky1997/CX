#include <cx/model/capnp_interface_codegen.hpp>
#include <cassert>
#include <expected>
#include <string_view>

namespace iface = cx::model::capnp::interface_model;
namespace codegen = cx::model::capnp::interface_codegen;
namespace schema = cx::model::capnp::schema;

int main() {
    auto doc=iface::parse(R"(@0xaaaaaaaaaaaaaaaa;
using Other = import "remote.capnp";
interface Service {
    call @0 (items :List(Other.Row)) -> (accepted :Other.Status);
})");
    assert(doc && doc->imports.size()==1);
    assert(!codegen::generate(*doc));
    const auto loader=[](std::string_view key,std::string_view containing)
        -> std::expected<schema::ImportSource,schema::Error> {
        if(key!="remote.capnp" || containing!="service.capnp")
            return std::unexpected(schema::Error{{},"unknown import source"});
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
    doc->declaration.methods[0].parameters[0].type.arguments[0].name="Other.Unknown";
    assert(!codegen::generate(*doc,"service.capnp",loader,{"sample"}));
}
