// SPDX-License-Identifier: Apache-2.0
#include "../src/native_capnp_generation.hpp"

#include <algorithm>
#include <cassert>
#include <string_view>
#include <variant>

namespace {
namespace schema = cx::model::capnp::schema;
namespace files = cx::model::capnp::generated_files;

void test_header_and_module() {
    const std::string source = R"(@0xbad0bad0bad0bad1;
using Other = import "other.capnp";
struct Person { name @0 :Text; }
)";
    const schema::ImportSourceLoader loader = [](std::string_view key, std::string_view)
        -> std::expected<schema::ImportSource, schema::Error> {
        if (key == "other.capnp")
            return schema::ImportSource{"schemas/other.capnp", "@0xbad0bad0bad0bad2; struct Other {}"};
        return std::unexpected(schema::Error{{}, "unexpected import"});
    };
    cx::NativeCapnpGenerationOptions options;
    options.input = "schemas/person.capnp";
    options.stem = "demo/person";
    options.configuration = "Debug";
    options.module_name = "demo.person";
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
        assert(!output.source.empty());
    }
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
