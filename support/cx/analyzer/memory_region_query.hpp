// SPDX-License-Identifier: Apache-2.0
#pragma once
#include <nlohmann/json.hpp>

namespace cx::analyzer {
// Owns the supplied report. Queries retain original records and never resolve
// identities outside this report. A query is a JSON object with optional
// materialId, function, symbol, instruction, slot, temporary and definition
// filters. Definition selects a source instruction ID in a reaching-definitions
// row's definitions array. Instruction selects the load independently.
class MemoryRegionQuery {
public:
    explicit MemoryRegionQuery(nlohmann::json report);
    nlohmann::json query(const nlohmann::json& filters = nlohmann::json::object()) const;
private:
    nlohmann::json report_;
};

nlohmann::json memory_region_query(const nlohmann::json& report,
                                   const nlohmann::json& filters);
}
