// SPDX-License-Identifier: Apache-2.0
#pragma once
#include <cx/json_profile.hpp>

namespace cx::analyzer {
// Query one owned LowIR report. Optional filters are materialId, function,
// symbol, instruction, storageOrigin, opcode and order. Instruction matches
// either endpoint of a candidate. Storage origins are compared as JSON values.
// Compiler records are retained verbatim in the returned value. Candidates
// alone establish neither reads-from nor happens-before.
nlohmann::json atomic_candidates_query(const nlohmann::json& report,
                                      const nlohmann::json& query);
}
