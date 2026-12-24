// SPDX-License-Identifier: Apache-2.0
#pragma once
#include "capnp_schema_layout.hpp"
#include <expected>
#include <string>
#include <string_view>
namespace cx::model::capnp::schema {
struct BoundCodegenOptions {
    LayoutOptions layout{};
    std::size_t max_output_bytes=8*1024*1024;
    bool emit_source_metadata=true;
    bool emit_json_fields=true;
};
// Emits owning C++23 types and actual cx::model::capnp wire_schema descriptors.
// Cyclic owning graphs, unresolved imports, groups and generic parameters report
// a source error rather than receiving a guessed C++ representation or ABI slot.
std::expected<std::string,Error> generate_bound_cpp(const Document&,std::string_view cpp_namespace,
                                                   BoundCodegenOptions options={});
} // namespace cx::model::capnp::schema
