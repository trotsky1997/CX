// SPDX-License-Identifier: Apache-2.0
#pragma once
#include "cx.hpp"
#include <cx/analyzer/dependency_invalidation.hpp>

namespace cx {

// Plans collection refreshes using persisted identities and caller-supplied changes.
// The caller obtains changes through analyzer_input_changes. No files are read here.
// Unit indices refer to the original collection's units array.
// An incomplete dependency binding requires a full collection refresh.
// Context identities include the persisted compilation context and unit identity.
// The result contains fullRefresh, reasons and affectedUnits.
Json analyzer_project_invalidation(const Path& root, const Json& collection,
                                   const Json& changed_inputs);

} // namespace cx
