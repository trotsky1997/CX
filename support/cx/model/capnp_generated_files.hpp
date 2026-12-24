// SPDX-License-Identifier: Apache-2.0
#pragma once

#include "capnp_module_codegen.hpp"
#include "capnp_interface_codegen.hpp"

#include <expected>
#include <string>
#include <variant>
#include <vector>

namespace cx::model::capnp::generated_files {

enum class SourceKind {
    schema_header,
    schema_module,
    interface_header,
};

// Paths are logical, relative POSIX-style paths. No filesystem access occurs.
struct SourceRecord {
    SourceKind kind;
    std::string path;
    std::string source_identity;
    std::vector<std::string> dependencies;
};

struct GeneratedFile {
    SourceRecord record;
    std::string source;
};

struct OutputOptions {
    // Relative output stem without a generated extension, e.g. demo/person.
    std::string stem;
    // Caller-defined identity of the input schema.
    std::string source_identity;
    // Identities of imported sources. The planner sorts and deduplicates these.
    std::vector<std::string> dependencies;
};

struct SchemaOptions {
    OutputOptions output;
    std::string cpp_namespace;
    // An empty name requests only the standalone header.
    std::string module_name;
    schema::ModuleCodegenMode module_mode = schema::ModuleCodegenMode::standalone;
    schema::BoundCodegenOptions bound_options{};
    bool emit_header = true;
};

struct InterfaceOptions {
    OutputOptions output;
    interface_codegen::Options codegen;
};

struct PlanningError {
    std::string message;
};

// Preserve native generator errors without discarding their location or kind.
using Error = std::variant<PlanningError, schema::Error, interface_codegen::Error>;
using Files = std::vector<GeneratedFile>;

// Emits <stem>.hpp and, when requested, <stem>.cppm in that order.
// At least one output must be requested. Failure returns no partial output.
std::expected<Files, Error> plan_schema(
    const schema::Document& document, const SchemaOptions& options);

// Emits <stem>.interface.hpp using the native interface generator.
std::expected<Files, Error> plan_interface(
    const interface_codegen::InterfaceModel::Document& document,
    const InterfaceOptions& options);

// Use the supplied loader for imported method types. The root identity is
// taken from options.output.source_identity.
std::expected<Files, Error> plan_interface(
    const interface_codegen::InterfaceModel::Document& document,
    const schema::ImportSourceLoader& loader, const InterfaceOptions& options);

} // namespace cx::model::capnp::generated_files
