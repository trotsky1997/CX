#include <cx/model/capnp_interface_codegen.hpp>

#include <cassert>
#include <string>

using namespace cx::model::capnp;

int main() {
    interface_model::Document doc;
    doc.file_id = 0x1234;
    doc.declaration.name = "Greeter";
    interface_model::Method method;
    method.name = "greet";
    method.ordinal = 2;
    method.parameters.push_back({"name", {"Text", {}}, {}});
    method.results.push_back({"message", {"Text", {}}, {}});
    doc.declaration.methods.push_back(method);

    auto generated = interface_codegen::generate(doc, {"sample::api"});
    assert(generated);
    assert(generated->find("namespace sample") != std::string::npos);
    assert(generated->find("interface_id = 4660ULL") != std::string::npos);
    assert(generated->find("greet_ordinal = 2") != std::string::npos);
    assert(generated->find("struct CxRpc_Greeter_greet_Request") != std::string::npos);
    assert(generated->find("std::string name") != std::string::npos);
    assert(generated->find("struct CxRpc_Greeter_greet_Results") != std::string::npos);
    assert(generated->find("make_service_method<interface_id, greet_ordinal") != std::string::npos);
    assert(generated->find("make_router(") != std::string::npos);
    assert(generated->find("router.add<interface_id, greet_ordinal") != std::string::npos);
    assert(generated->find("using Greeter = CxRpc_Greeter") != std::string::npos);

    doc.declaration.methods[0].parameters[0].type = {"UnknownThing", {}};
    auto rejected = interface_codegen::generate(doc);
    assert(!rejected);
    assert(rejected.error().message.find("Unresolved") != std::string::npos);
}
