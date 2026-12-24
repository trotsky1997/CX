// SPDX-License-Identifier: Apache-2.0
#pragma once

#include "capnp_bound_codegen.hpp"
#include "capnp_schema_codegen.hpp"

#include <expected>
#include <string>
#include <string_view>

namespace cx::model::capnp::schema {

// Selects the native owning model generator used for a module interface.
enum class ModuleCodegenMode {
    standalone,
    bound,
};

struct ModuleCodegenOptions {
    // Must be a valid C++ module name, such as "cx.generated.person".
    // The name is emitted verbatim in the module declaration.
    std::string_view module_name;
    std::string_view cpp_namespace;
    ModuleCodegenMode mode = ModuleCodegenMode::standalone;
    BoundCodegenOptions bound_options{};
};

// Generates native model declarations and places them in an exported module
// declaration. Errors from the selected native generator are returned intact.
// The generated native source is preserved byte-for-byte inside the export
// block, so its declarations retain their original names and metadata.
std::expected<std::string, Error> generate_module_cpp(
    const Document& document, ModuleCodegenOptions options);

} // namespace cx::model::capnp::schema
