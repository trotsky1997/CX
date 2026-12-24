// SPDX-License-Identifier: Apache-2.0
#pragma once

#include "context.hpp"

namespace cx::analyzer {

// Bridge CXC COFF linker resolutions to explicit material-local LowIR identities.
// Request fields are linkReport, mappings, and optional positive maxRecords.
// Each mapping contains materialId, symbol, object, and nativeSymbol.
// The returned linkEdges array can be passed to compose_ctu_effects.
// Invalid request structure and exceeded limits throw Error.
Json compose_coff_ctu_links(const Json& request);

} // namespace cx::analyzer
