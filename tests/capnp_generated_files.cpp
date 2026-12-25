// SPDX-License-Identifier: Apache-2.0
#include <cx/model/capnp_generated_files.hpp>
#include <cx/model/capnp_schema_bundle.hpp>

#include <cassert>
#include <iostream>
#include <string>
#include <variant>
#include <vector>

namespace files = cx::model::capnp::generated_files;
namespace schema = cx::model::capnp::schema;

int main() {
    // Exercise the real schema parser with an in-memory source bundle.
    auto bundle = schema::CapnpSchemaBundle::create("/schemas", {
        {"person.capnp", "@0x9eb32e19f86ee174;\nstruct Person { name @0 :Text; age @1 :UInt32; }\n"}
    });
    assert(bundle);
    auto graph = bundle->parse_graph("person.capnp");
    assert(graph);

    // Generate from an actual parsed source document, not an empty placeholder.
    const auto* node=graph->find(graph->root_identity);
    assert(node&&node->identity=="/schemas/person.capnp");
    const auto& document=node->document;
    files::SchemaOptions options;
    options.output = {"./demo//person", "/schemas/person.capnp", {"z.capnp", "a.capnp", "z.capnp"}};
    options.cpp_namespace = "demo::model";
    options.module_name = "demo.person";
    auto result = files::plan_schema(document, options);
    assert(result);
    assert(result->size() == 2);
    auto header = schema::generate_cpp(document, options.cpp_namespace);
    assert(header);
    assert((*result)[0].source == *header);
    assert(header->find("Person")!=std::string::npos&&header->find("name")!=std::string::npos&&header->find("age")!=std::string::npos);
    schema::ModuleCodegenOptions module{};
    module.module_name = options.module_name;
    module.cpp_namespace = options.cpp_namespace;
    auto module_source = schema::generate_module_cpp(document, module);
    assert(module_source);
    assert((*result)[1].source == *module_source);
    assert(module_source->find("export module demo.person;")!=std::string::npos);
    assert(module_source->find("Person")!=std::string::npos);
    assert((*result)[0].record.kind == files::SourceKind::schema_header);
    assert((*result)[1].record.kind == files::SourceKind::schema_module);
    assert((*result)[0].record.path == "demo/person.hpp");
    assert((*result)[1].record.path == "demo/person.cppm");
    const std::vector<std::string> dependencies{"a.capnp", "z.capnp"};
    for (const auto& file : *result) {
        assert(file.record.source_identity == "/schemas/person.capnp");
        assert(file.record.dependencies == dependencies);
    }
    options.emit_header = false;
    auto module_only = files::plan_schema(document, options);
    assert(module_only && module_only->size() == 1);
    assert(module_only->front().source == *module_source);
    options.module_name.clear();
    auto no_output = files::plan_schema(document, options);
    assert(!no_output && std::holds_alternative<files::PlanningError>(no_output.error()));

    options.emit_header = true;
    for (const auto* stem : {"", "/absolute", "../escape", "a/../b", "a\\b", "C:/file", "a/", "a/."}) {
        options.output.stem = stem;
        auto invalid = files::plan_schema(document, options);
        assert(!invalid && std::holds_alternative<files::PlanningError>(invalid.error()));
    }
    options.output.stem = "person";
    options.output.dependencies.push_back("");
    auto empty_dependency = files::plan_schema(document, options);
    assert(!empty_dependency && std::holds_alternative<files::PlanningError>(empty_dependency.error()));

    files::InterfaceOptions interface_options;
    interface_options.output = {"demo/service", "/schemas/service.capnp", {"/schemas/remote.capnp","/schemas/remote.capnp"}};
    interface_options.codegen.cpp_namespace="demo::service";
    namespace iface=cx::model::capnp::interface_model;
    namespace codegen=cx::model::capnp::interface_codegen;
    auto service=iface::parse(R"(@0xaaaaaaaaaaaaaaaa;
using Other = import "remote.capnp";
interface Service {
    call @0 (items :List(Other.Row)) -> (accepted :Other.Status);
})");
    assert(service&&service->imports.size()==1);
    auto interface_bundle=schema::CapnpSchemaBundle::create("/schemas", {
        {"remote.capnp", "@0xbbbbbbbbbbbbbbbb; struct Row { value @0 :UInt32; } enum Status { ok @0; rejected @1; }"}
    });
    assert(interface_bundle);
    auto loader=interface_bundle->loader();
    auto native_interface=codegen::generate(*service,interface_options.output.source_identity,loader,interface_options.codegen);
    assert(native_interface);
    auto planned=files::plan_interface(*service,loader,interface_options);
    assert(planned&&planned->size()==1);
    assert(planned->front().record.kind==files::SourceKind::interface_header);
    assert(planned->front().record.path=="demo/service.interface.hpp");
    assert(planned->front().record.source_identity=="/schemas/service.capnp");
    assert(planned->front().record.dependencies==std::vector<std::string>{"/schemas/remote.capnp"});
    assert(planned->front().source==*native_interface);
    assert(native_interface->find("CxRpc_Service_call_Request")!=std::string::npos);
    assert(native_interface->find("call_ordinal = 0")!=std::string::npos);
    auto unsupported=files::plan_interface(*service,interface_options);
    assert(!unsupported&&std::holds_alternative<codegen::Error>(unsupported.error()));
    auto invalid=interface_options;
    invalid.output.source_identity.clear();
    auto bad=files::plan_interface(*service,loader,invalid);
    assert(!bad&&std::holds_alternative<files::PlanningError>(bad.error()));
    std::cout<<"PASS actual generated-files planner source identity and native outputs\n"
             <<"Observed header_bytes="<<header->size()<<" module_bytes="<<module_source->size()
             <<" interface_bytes="<<native_interface->size()<<" outputs=3 deduplicated_schema_deps=2"
             <<" deduplicated_interface_deps=1 missing_loader_error=1 missing_identity_error=1\n";
}
