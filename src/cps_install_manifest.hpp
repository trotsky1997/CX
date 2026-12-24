// SPDX-License-Identifier: Apache-2.0
#pragma once

#include "cps.hpp"

#include <vector>

namespace cx::cps {

// An artifact is an explicitly declared file. `source` names the installed or
// staged input and `destination` is relative to the installation prefix.
// Kinds: base, appendix, component, link, runtime, module, debug, header,
// metadata, generated, tool or host-runtime. Generated files are existing
// explicit inputs; host tool/runtime records are separate from target staging.
struct InstallArtifact {
    Path source;
    Path destination;
    string kind;
    string component;
};

struct InstallManifestOptions {
    string package;
    string version;
    Path prefix;
    Path descriptor; // Relative to prefix; defaults to <package>.cps.
    std::vector<InstallArtifact> artifacts;
};

struct InstallRecord {
    Path source;
    Path destination; // Relative to the installation prefix.
    string kind;
    string component;
};

// A value-only, deterministic plan. It performs no filesystem operations.
struct InstallPlan {
    string package;
    string version;
    Path prefix;
    Path descriptor;
    std::vector<InstallRecord> records;
};

// Rejects empty/absolute destinations, parent traversal, unknown kinds, and
// duplicate destinations. Records are ordered by kind, destination, component,
// then source so equivalent input sets produce identical plans.
Result<InstallPlan> installation_plan(const InstallManifestOptions&);

// Builds an owning JSON manifest from a plan. All stored paths are strings;
// paths in `files` remain relative to the installation prefix.
Result<Json> owning_manifest(const InstallPlan&);

} // namespace cx::cps
