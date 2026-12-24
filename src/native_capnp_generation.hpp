// SPDX-License-Identifier: Apache-2.0
#pragma once

#include <cx/model/capnp_generated_files.hpp>
#include <cx/model/capnp_import_graph.hpp>
#include <expected>
#include <string>
#include <vector>

namespace cx {

struct NativeCapnpGenerationOptions {
    // Explicit local input identity, passed to the native import parser.
    std::string input;
    // Relative POSIX-style stem beneath the configuration directory.
    std::string stem;
    std::string configuration;
    std::string cpp_namespace;
    std::string module_name;
    model::capnp::schema::ModuleCodegenMode module_mode =
        model::capnp::schema::ModuleCodegenMode::standalone;
    model::capnp::schema::BoundCodegenOptions bound_options{};
    bool emit_header = true;
};

struct NativeCapnpGenerationAction {
    std::string source_identity;
    std::string configuration;
    std::vector<std::string> inputs;
    // Output paths, kinds, identities and generated source are supplied by
    // the native generator. Paths include the configuration directory.
    model::capnp::generated_files::Files outputs;
};

// Plan a single explicit schema input. Source text and imported source are
// supplied by the caller. No filesystem writes or processes are performed.
std::expected<NativeCapnpGenerationAction, model::capnp::generated_files::Error>
plan_native_capnp_generation(
    const NativeCapnpGenerationOptions& options,
    const std::string& source,
    const model::capnp::schema::ImportSourceLoader& loader);

} // namespace cx
