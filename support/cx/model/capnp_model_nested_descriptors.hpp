// SPDX-License-Identifier: Apache-2.0
#pragma once

#include "capnp_descriptor_schema_emit.hpp"
#include "capnp_schema_layout.hpp"
#include "capnp_bound_codegen.hpp"

#include <cstdint>
#include <expected>
#include <string>
#include <string_view>
#include <vector>

namespace cx::model::capnp::schema {

// A field owns its spelling and its complete native wire type. Ordinals are
// supplied by the caller and are preserved through schema generation.
struct NestedDescriptorField {
    std::string name;
    std::uint16_t ordinal = 0;
    Type type;
    std::optional<std::string> default_expression;
    bool union_member = false; // Member of the model's anonymous union, if any.
};

struct NestedDescriptorModel {
    std::string name;
    std::vector<NestedDescriptorField> fields;
};

struct NestedDescriptorEnumerator {
    std::string name;
    std::uint16_t ordinal = 0;
};

struct NestedDescriptorEnum {
    std::string name;
    std::vector<NestedDescriptorEnumerator> enumerators;
};

struct NestedDescriptorError {
    std::vector<Error> errors;
};

// Owns the descriptor's validated AST and the compiled layout together.
struct NestedDescriptorBinding {
    Document document;
    LayoutDocument layout;
};

std::expected<NestedDescriptorBinding,NestedDescriptorError>
bind_nested_descriptor_schema(std::string_view file_name,std::uint64_t file_id,
                              const std::vector<NestedDescriptorModel>& models,
                              const std::vector<NestedDescriptorEnum>& enumerations = {});

// Returns the actual AST consumed by layout_document, bound code generation and
// dynamic input/encoding. file_name is diagnostic provenance, not a file write.
std::expected<Document,NestedDescriptorError>
describe_nested_descriptor_schema(std::string_view file_name,std::uint64_t file_id,
                                  const std::vector<NestedDescriptorModel>& models,
                              const std::vector<NestedDescriptorEnum>& enumerations = {});

// Builds one local Cap'n Proto file containing all named structures and enums.
// A named type must refer to a declaration in this bundle; primitive and List types are
// represented with Type arguments directly.
std::expected<std::string, NestedDescriptorError>
emit_nested_descriptor_schema(std::string_view file_name,
                              std::uint64_t file_id,
                              const std::vector<NestedDescriptorModel>& models,
                              const std::vector<NestedDescriptorEnum>& enumerations = {});

// One owning descriptor source drives both dynamic wire use and generated
// bound C++ source. Failures preserve the descriptor/codegen diagnostic.
struct NestedDescriptorGeneratedBinding {
    NestedDescriptorBinding binding;
    std::string cpp_source;
};

inline std::expected<NestedDescriptorGeneratedBinding,NestedDescriptorError>
generate_nested_descriptor_binding(std::string_view file_name,std::uint64_t file_id,
    const std::vector<NestedDescriptorModel>& models,
    const std::vector<NestedDescriptorEnum>& enumerations,
    std::string_view cpp_namespace,BoundCodegenOptions options={}) {
    auto binding=bind_nested_descriptor_schema(file_name,file_id,models,enumerations);
    if(!binding)return std::unexpected(std::move(binding.error()));
    auto generated=generate_bound_cpp(binding->document,cpp_namespace,options);
    if(!generated) {
        auto error=std::move(generated.error());
        error.message=std::string(file_name)+": "+error.message;
        return std::unexpected(NestedDescriptorError{{std::move(error)}});
    }
    return NestedDescriptorGeneratedBinding{std::move(*binding),std::move(*generated)};
}

} // namespace cx::model::capnp::schema
