// SPDX-License-Identifier: Apache-2.0
#include <cx/model/capnp_module_codegen.hpp>
#include "capnp_cli_module_codegen.hpp"
#include <cassert>
#include <fstream>
#include <iostream>
#include <string>
#include <string_view>

namespace schema = cx::model::capnp::schema;
namespace {

std::size_t occurrences(std::string_view text, std::string_view needle) {
    std::size_t count = 0, from = 0;
    while ((from = text.find(needle, from)) != std::string_view::npos) {
        ++count;
        from += needle.size();
    }
    return count;
}

void check_module(std::string_view module, std::string_view header, std::string_view name) {
    assert(module.starts_with("module;\n"));
    const auto export_line = std::string("export module ") + std::string(name) + ";\n\nexport {\n";
    const auto exported = module.find(export_line);
    assert(exported != std::string_view::npos);
    const auto start = module.find("namespace cx {");
    const auto original_start = header.find("namespace cx {");
    assert(start != std::string_view::npos && original_start != std::string_view::npos);
    assert(start > exported && module.substr(start, header.size() - original_start) == header.substr(original_start));
    assert(module.ends_with("}\n"));
    assert(module.find("#include", exported) == std::string_view::npos);
    const auto headers = occurrences(header, "#include");
    assert(headers > 0 && occurrences(module.substr(0, exported), "#include") == headers);
    assert(module.find("struct Entry", exported) != std::string_view::npos);
}

} // namespace

int main(int argc, char** argv) {
    auto document = schema::parse(R"capnp(@0xabcdef1234567801;
struct Entry {
    amount @0 :UInt32;
    title @1 :Text;
    values @2 :List(UInt16);
}
)capnp");
    assert(document);
    const auto standalone = schema::generate_module_cpp(*document,
        {.module_name="cx.test.model.standalone", .cpp_namespace="cx::test::model"});
    const auto bound = schema::generate_module_cpp(*document,
        {.module_name="cx.test.model.bound", .cpp_namespace="cx::test::model",
         .mode=schema::ModuleCodegenMode::bound});
    const auto standalone_header = schema::generate_cpp(*document, "cx::test::model");
    const auto bound_header = schema::generate_bound_cpp(*document, "cx::test::model");
    assert(standalone && standalone_header && bound && bound_header);
    check_module(*standalone, *standalone_header, "cx.test.model.standalone");
    check_module(*bound, *bound_header, "cx.test.model.bound");
    assert(bound->find("cx_capnp") != std::string::npos);
    assert(*standalone != *bound);
    // The actual CLI routing helper converts :: namespace separators to dots,
    // chooses the correct native generator, and preserves standalone defaults.
    const auto cli_default = cx::capnp_cli::generate_module(*document, "cx::test::model", "");
    const auto cli_standalone = cx::capnp_cli::generate_module(*document, "cx::test::model", "standalone");
    const auto cli_bound = cx::capnp_cli::generate_module(*document, "cx::test::model", "bound");
    const auto native_cli_standalone = schema::generate_module_cpp(*document,
        {.module_name="cx.test.model", .cpp_namespace="cx::test::model"});
    const auto native_cli_bound = schema::generate_module_cpp(*document,
        {.module_name="cx.test.model", .cpp_namespace="cx::test::model", .mode=schema::ModuleCodegenMode::bound});
    assert(cli_default && cli_standalone && cli_bound && native_cli_standalone && native_cli_bound);
    assert(*cli_default == *native_cli_standalone && *cli_standalone == *native_cli_standalone);
    assert(*cli_bound == *native_cli_bound && *cli_bound != *cli_standalone);
    assert(!cx::capnp_cli::generate_module(*document, "cx::test::model", "invalid"));

    auto defaults = schema::parse("@0xabcdef1234567801; struct Entry { amount @0 :UInt32 = 7; }");
    assert(defaults);
    auto default_bound = schema::generate_module_cpp(*defaults,
        {.module_name="cx.test.defaults", .cpp_namespace="cx::test::model",
         .mode=schema::ModuleCodegenMode::bound});
    auto default_header = schema::generate_bound_cpp(*defaults, "cx::test::model");
    auto default_standalone = schema::generate_module_cpp(*defaults,
        {.module_name="cx.test.defaults", .cpp_namespace="cx::test::model"});
    assert(default_bound && default_header);
    check_module(*default_bound, *default_header, "cx.test.defaults");
    auto scalar_header = schema::generate_cpp(*defaults, "cx::test::model");
    assert(default_standalone && scalar_header);
    check_module(*default_standalone, *scalar_header, "cx.test.defaults");
    assert(default_standalone->find("std::uint32_t{7ULL}") != std::string::npos);
    auto pointer_default = schema::parse("@0xabcdef1234567801; struct Entry { title @0 :Text = \"hi\"; }");
    assert(pointer_default);
    auto pointer_failure = schema::generate_module_cpp(*pointer_default,
        {.module_name="cx.test.pointer", .cpp_namespace="cx::test::model"});
    assert(!pointer_failure && pointer_failure.error().message.find("Non-scalar defaults are unsupported") != std::string::npos);
    std::size_t errors = 2;
    for (auto name : {"", "cx..model", "cx.model.", "9model", "cx/model"}) {
        auto invalid = schema::generate_module_cpp(*document,
            {.module_name=name, .cpp_namespace="cx::test::model"});
        assert(!invalid);
        ++errors;
    }
    auto generic = schema::parse("@0xabcdef1234567801; struct Box(T) { value @0 :T; }");
    assert(generic);
    auto failure = schema::generate_module_cpp(*generic,
        {.module_name="cx.test.generic", .cpp_namespace="cx::test::model"});
    auto direct_failure = schema::generate_cpp(*generic, "cx::test::model");
    assert(!failure && !direct_failure && failure.error().message == direct_failure.error().message &&
           failure.error().location.offset == direct_failure.error().location.offset);
    ++errors;

    auto empty = schema::parse("@0xabcdef1234567801;");
    assert(empty);
    for (auto mode : {schema::ModuleCodegenMode::standalone, schema::ModuleCodegenMode::bound}) {
        auto result = schema::generate_module_cpp(*empty,
            {.module_name="cx.test.empty", .cpp_namespace="cx::test::empty", .mode=mode});
        assert(result && result->starts_with("module;\n") &&
               result->find("export module cx.test.empty;\n\nexport {\n") != std::string::npos &&
               result->ends_with("}\n"));
    }
    if (argc == 3) {
        std::ofstream standalone_file(argv[1]), bound_file(argv[2]);
        standalone_file << *standalone;
        bound_file << *bound;
        assert(standalone_file && bound_file);
    }
    std::cout << "standalone_bytes=" << standalone->size() << " bound_bytes=" << bound->size()
              << " standalone_prelude_includes=" << occurrences(*standalone, "#include")
              << " bound_prelude_includes=" << occurrences(*bound, "#include")
              << " source_bodies_equal=4 empty_modes=2 cli_mode_source_equal=3 diagnostics=" << errors << '\n';
}
