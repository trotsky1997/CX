// SPDX-License-Identifier: Apache-2.0
#include "../src/native_capnp_generation.hpp"

#include <algorithm>
#include <cassert>
#include <iostream>
#include <string_view>
#include <variant>

namespace {
namespace schema = cx::model::capnp::schema;
namespace files = cx::model::capnp::generated_files;

void test_header_and_module() {
    const std::string source = R"(@0xbad0bad0bad0bad1;
using Other = import "other.capnp";
struct Person { name @0 :Text; row @1 :Other.Other; }
)";
    const schema::ImportSourceLoader loader = [](std::string_view key, std::string_view)
        -> std::expected<schema::ImportSource, schema::Error> {
        if (key == "other.capnp")
            return schema::ImportSource{"schemas/other.capnp", "@0xbad0bad0bad0bad2; struct Other { value @0 :UInt16; }"};
        return std::unexpected(schema::Error{{}, "unexpected import"});
    };
    cx::NativeCapnpGenerationOptions options;
    options.input = "schemas/person.capnp";
    options.stem = "demo/person";
    options.configuration = "Debug";
    options.module_name = "demo.person";
    options.cpp_namespace = "demo";
    options.module_mode = schema::ModuleCodegenMode::bound;
    auto result = cx::plan_native_capnp_generation(options, source, loader);
    assert(result);
    assert(result->source_identity == options.input);
    assert(result->configuration == "Debug");
    assert(result->inputs.size() == 2);
    assert(result->inputs[0] == options.input);
    assert(result->inputs[1] == "schemas/other.capnp");
    assert(result->outputs.size() == 2);
    assert(result->outputs[0].record.kind == files::SourceKind::schema_header);
    assert(result->outputs[0].record.path == "Debug/demo/person.hpp");
    assert(result->outputs[1].record.kind == files::SourceKind::schema_module);
    assert(result->outputs[1].record.path == "Debug/demo/person.cppm");
    for (const auto& output : result->outputs) {
        assert(output.record.source_identity == options.input);
        assert(output.record.dependencies == std::vector<std::string>{"schemas/other.capnp"});
        assert(output.source.find("cx_capnp") != std::string::npos);
        assert(output.source.find("struct Person") != std::string::npos);
        assert(output.source.find("uint16_t value") != std::string::npos);
    }
    assert(result->outputs[1].source.find("export module demo.person;") != std::string::npos);
    const auto namespace_header = result->outputs[0].source.find("namespace demo {");
    const auto namespace_module = result->outputs[1].source.find("namespace demo {");
    assert(namespace_header != std::string::npos && namespace_module != std::string::npos);
    assert(result->outputs[1].source.substr(namespace_module, result->outputs[0].source.size() - namespace_header) ==
           result->outputs[0].source.substr(namespace_header));
    std::cout << "linked_inputs=" << result->inputs.size() << " bound_outputs=" << result->outputs.size()
              << " header_bytes=" << result->outputs[0].source.size()
              << " module_bytes=" << result->outputs[1].source.size() << " body_equal=1\n";
    auto unsupported=options;
    unsupported.module_mode=schema::ModuleCodegenMode::standalone;
    assert(!cx::plan_native_capnp_generation(unsupported, source, loader));
    options.configuration = "Release";
    options.module_name.clear();
    auto release = cx::plan_native_capnp_generation(options, source, loader);
    assert(release && release->outputs.size() == 1);
    assert(release->outputs[0].record.path == "Release/demo/person.hpp");
}

void test_errors() {
    const schema::ImportSourceLoader loader = [](std::string_view, std::string_view)
        -> std::expected<schema::ImportSource, schema::Error> {
        return std::unexpected(schema::Error{{}, "missing import"});
    };
    cx::NativeCapnpGenerationOptions options;
    options.input = "schemas/test.capnp";
    options.stem = "test";
    auto missing = cx::plan_native_capnp_generation(options,
        "@0xbad0bad0bad0bad1; using Other = import \"missing.capnp\";", loader);
    assert(!missing);
    assert(std::holds_alternative<schema::Error>(missing.error()));
    options.stem = "../escape";
    auto invalid = cx::plan_native_capnp_generation(options, "", loader);
    assert(!invalid && std::holds_alternative<files::PlanningError>(invalid.error()));
    options.stem = "test";
    options.emit_header = false;
    auto no_outputs = cx::plan_native_capnp_generation(options, "", loader);
    assert(!no_outputs && std::holds_alternative<files::PlanningError>(no_outputs.error()));
}
} // namespace

int main() {
    test_header_and_module();
    test_errors();
}
