// SPDX-License-Identifier: Apache-2.0
#pragma once

#include "cps.hpp"

namespace cx::cps {

// Returns an owning, source-only CPS primary file with public usage and mapped
// artifact/configuration locations. No filesystem writes are performed.
// `manifest` and `installation` are passed to public_components;
// `artifact_report` and `artifact_description` are passed to artifact_export.
// The public installation and each reported product require explicit mappings.
// Interface-only public components are retained as declared.
Result<Json> project_export_files(const Json& manifest,
                                  const Json& installation,
                                  const Json& artifact_report,
                                  const Json& artifact_description);

} // namespace cx::cps
