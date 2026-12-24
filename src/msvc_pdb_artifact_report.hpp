// SPDX-License-Identifier: Apache-2.0
#pragma once
#include "msvc_backend.hpp"

namespace cx::msvc {

// Summarize the outputs declared by explicit MSVC compile and link actions.
// The report is descriptive: it does not inspect or execute the artifacts.
Json pdb_artifact_report(const Json& toolchain, const Json& project);
// Consume an already assembled normal plan without replanning or opening inputs.
Json pdb_artifact_report(const Json& plan);

} // namespace cx::msvc
