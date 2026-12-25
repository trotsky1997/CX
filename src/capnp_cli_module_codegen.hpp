// SPDX-License-Identifier: Apache-2.0
#pragma once
#include <cx/model/capnp_module_codegen.hpp>
#include <string>
#include <string_view>
namespace cx::capnp_cli {
namespace schema = model::capnp::schema;
inline std::expected<std::string, schema::Error> generate_module(
    const schema::Document& document, std::string_view cpp_namespace, std::string_view selected_mode) {
    schema::ModuleCodegenMode mode = schema::ModuleCodegenMode::standalone;
    if (selected_mode == "bound") mode = schema::ModuleCodegenMode::bound;
    else if (!selected_mode.empty() && selected_mode != "standalone")
        return std::unexpected(schema::Error{{}, "module mode must be standalone or bound"});
    std::string name(cpp_namespace);
    for (auto at = name.find("::"); at != std::string::npos; at = name.find("::", at + 1))
        name.replace(at, 2, ".");
    return schema::generate_module_cpp(document, {name, cpp_namespace, mode});
}
} // namespace cx::capnp_cli
