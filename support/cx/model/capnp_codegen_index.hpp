// SPDX-License-Identifier: Apache-2.0
#pragma once

#include "capnp_import_graph.hpp"

#include <cstddef>
#include <expected>
#include <string>
#include <string_view>
#include <vector>

namespace cx::model::capnp::schema {

struct CodegenIndexOptions {
    // Prefix for generated C++ namespaces and module names. Each file's
    // identity-derived name is appended as a final component.
    std::string cpp_namespace = "cx::generated";
    std::size_t max_output_bytes = 8 * 1024 * 1024;
};

struct CodegenFile {
    std::string identity;
    std::string module_name;
    std::string header_name;
    // Target identities, sorted lexicographically for stable output.
    std::vector<std::string> dependencies;
    // Present when generate_cpp accepts this document. A generator error for
    // an unsupported document is retained here and does not discard the plan.
    std::expected<std::string, Error> generated_source;
    std::optional<Error> generation_error;
};

struct CodegenIndex {
    std::string root_identity;
    // Dependency-first topological order. Files at the same dependency depth
    // are ordered by identity.
    std::vector<CodegenFile> files;
};

// Build an owning generation plan from the resolved graph. This function does
// not load imports or interpret identities as filesystem paths. Output names
// are derived from identities by replacing non-identifier characters with '_'.
// Duplicate module/header outputs and cyclic or malformed graphs are errors.
std::expected<CodegenIndex, Error> build_codegen_index(
    const ImportGraph& graph, CodegenIndexOptions options = {});

} // namespace cx::model::capnp::schema
