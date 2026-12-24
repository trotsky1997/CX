// SPDX-License-Identifier: Apache-2.0
#pragma once
#include "context.hpp"
#include <string>

namespace cx::analyzer {

// Query identities within one cxc.editor-facts.v1 report. IDs retain their
// JSON type. Names are compared exactly. Results own all returned records.
// A result contains status, unit, matches and ambiguous. Each match contains
// the entity record and its explicitly linked occurrences and observations.
Json semantic_entities_by_id(const Json& report, const Json& id);
Json semantic_entities_by_name(const Json& report, const std::string& name);

} // namespace cx::analyzer
