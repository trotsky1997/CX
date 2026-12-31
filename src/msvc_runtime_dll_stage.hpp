// SPDX-License-Identifier: Apache-2.0
#pragma once
#include "document.hpp"
#include "filesystem.hpp"

#include <string>
#include <vector>

namespace cx::msvc {

struct RuntimeDllDeclaration {
    Path source;
    std::string dependency;
};

struct RuntimeDllStageOptions {
    Path destination_directory;
    bool replace = false;
};

struct RuntimeDllStageEntry {
    Path source;
    Path destination;
    std::vector<std::string> dependencies;
};

struct RuntimeDllStagePlan {
    RuntimeDllStageOptions options;
    std::vector<RuntimeDllDeclaration> declarations;
    std::vector<RuntimeDllStageEntry> entries;
    Json diagnostics = Json::array();
    bool ok = false;
};

// Only declared files participate. Relative paths are resolved against the
// current directory. Destination names use the declared source basename.
RuntimeDllStagePlan plan_runtime_dlls(const std::vector<RuntimeDllDeclaration>&,
                                     const RuntimeDllStageOptions&);

// Owns the local copies. Replans from declarations before performing I/O.
// The returned report includes completed copies and any failure diagnostics.
Json stage_runtime_dlls(const RuntimeDllStagePlan&);

} // namespace cx::msvc
