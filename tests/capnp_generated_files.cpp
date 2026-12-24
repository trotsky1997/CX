// SPDX-License-Identifier: Apache-2.0
#include <cx/model/capnp_generated_files.hpp>
#include <cx/model/capnp_schema_bundle.hpp>

#include <cassert>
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

    // Exercise the native generators with an empty native document. The graph
    // representation is independent of the generated-file planning API.
    schema::Document document{};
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
    schema::ModuleCodegenOptions module{};
    module.module_name = options.module_name;
    module.cpp_namespace = options.cpp_namespace;
    auto module_source = schema::generate_module_cpp(document, module);
    assert(module_source);
    assert((*result)[1].source == *module_source);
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
    interface_options.output = {"../bad", "/schemas/person.capnp", {}};
    cx::model::capnp::interface_model::Document interface_document{};
    auto invalid_interface = files::plan_interface(interface_document, interface_options);
    assert(!invalid_interface && std::holds_alternative<files::PlanningError>(invalid_interface.error()));
    interface_options.output.stem = "demo/service";
    auto native_interface = cx::model::capnp::interface_codegen::generate(interface_document, interface_options.codegen);
    auto interface_result = files::plan_interface(interface_document, interface_options);
    if (native_interface) {
        assert(interface_result && interface_result->size() == 1);
        assert(interface_result->front().record.kind == files::SourceKind::interface_header);
        assert(interface_result->front().record.path == "demo/service.interface.hpp");
        assert(interface_result->front().source == *native_interface);
    } else {
        assert(!interface_result);
        assert(std::holds_alternative<cx::model::capnp::interface_codegen::Error>(interface_result.error()));
    }
}
