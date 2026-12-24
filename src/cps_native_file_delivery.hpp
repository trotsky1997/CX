// SPDX-License-Identifier: Apache-2.0
#pragma once

#include "cps.hpp"

#include <vector>

namespace cx::cps {

enum class NativePublicFileKind { header, metadata, generated };

// All paths are explicit. Source is absolute, or relative to source_root.
// Destination and include_directory are relative to the package prefix.
struct NativePublicFile {
    Path source;
    Path destination;
    string component;
    NativePublicFileKind kind = NativePublicFileKind::header;
    std::optional<Path> include_directory;
};

struct NativeFileSetInput {
    string package;
    Path source_root;
    Path prefix;
    std::vector<NativePublicFile> files;
};

// An owning instruction for a delivery layer to copy one observed file.
struct NativeFileCopy {
    string package;
    string component;
    NativePublicFileKind kind;
    Path source;
    Path destination; // Prefix-relative.
};

struct NativeFileSetPlan {
    string package;
    Path prefix;
    std::vector<NativeFileCopy> copies;
    // Component name -> CPS usage fragment containing its includes array.
    // Merge these includes into the corresponding exported components.
    Json component_usage = Json::object();
};

// Inspects only explicitly declared files and their ancestors. Both roots must
// be absolute. Symlinks in source paths are rejected. Generated files must
// already exist. The plan performs no copying and creates no directories.
// Destinations must be unique, relative and free of parent traversal.
Result<NativeFileSetPlan> native_file_set_plan(const NativeFileSetInput&);

} // namespace cx::cps
