// SPDX-License-Identifier: Apache-2.0
#pragma once
#include "cx.hpp"
#include <optional>

namespace cx {

// Identities are the exact identifiers supplied by the project/build caller.
struct NativeToolchainContextKey {
    string project, target, profile, source;
};

// Owns every field, including the original argv and optional CPP2 provenance.
struct NativeToolchainContext {
    NativeToolchainContextKey key;
    string compiler_family;
    Path executable, directory;
    Strings arguments;
    std::optional<Json> cpp2_origin;
};

enum class NativeToolchainSelectionStatus {
    selected, invalid_request, not_found, ambiguous, invalid_row
};

struct NativeToolchainSelection {
    NativeToolchainSelectionStatus status = NativeToolchainSelectionStatus::not_found;
    std::optional<NativeToolchainContext> context;
};

// Select from a supplied array of normalized build/material report rows.
// Each row has kind ("native"), project, target, profile, source, and compiler.
// compiler contains family, executable, directory and arguments (an argv array).
// cpp2Origin, when present and non-null, is retained verbatim.
// The caller supplies identities in the same spelling as the report. No paths
// are resolved against the process working directory and no files are accessed.
// Multiple matching native rows are ambiguous, including identical rows.
NativeToolchainSelection select_native_toolchain_context(
    const Json& rows, const NativeToolchainContextKey& key);

} // namespace cx
