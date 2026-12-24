// SPDX-License-Identifier: Apache-2.0
#pragma once

#include "cps.hpp"

namespace cx::cps {

// Produces Foo.cps and, when needed, Foo@Configuration.cps documents.
// Configuration documents contain only name, configuration, and component
// attribute overrides; merge_documents can reconstruct the original package.
Result<std::map<string, Json>> export_split_documents(const Json& description);

} // namespace cx::cps
