// SPDX-License-Identifier: Apache-2.0
#include "../support/cx/model/capnp_module_codegen.hpp"

#include <cassert>
#include <string>
#include <string_view>

namespace {

void module_fragment_is_exported_without_renaming() {
    // This exercises the complete public generation entry point with an empty
    // schema document, which is a valid source input for the native generator.
    cx::model::capnp::schema::Document document{};
    const auto result = cx::model::capnp::schema::generate_module_cpp(
        document, {.module_name = "cx.test.empty",
                  .cpp_namespace = "cx::test::empty"});

    assert(result.has_value());
    assert(result->starts_with("export module cx.test.empty;\n\nexport {\n"));
    assert(result->ends_with("} // export\n"));
}

void bound_mode_uses_native_bound_generator() {
    cx::model::capnp::schema::Document document{};
    const auto result = cx::model::capnp::schema::generate_module_cpp(
        document, {.module_name = "cx.test.bound",
                  .cpp_namespace = "cx::test::bound",
                  .mode = cx::model::capnp::schema::ModuleCodegenMode::bound});

    assert(result.has_value());
    assert(result->starts_with("export module cx.test.bound;\n\nexport {\n"));
    assert(result->ends_with("} // export\n"));
}

} // namespace

int main() {
    module_fragment_is_exported_without_renaming();
    bound_mode_uses_native_bound_generator();
}
