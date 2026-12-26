// SPDX-License-Identifier: Apache-2.0
#pragma once
#include <cx/json_profile.hpp>

namespace cx::analyzer {
// Owns the supplied report. Queries retain original records and never resolve
// identities outside this report. A query is a JSON object with optional
// materialId, function, symbol, instruction, slot, temporary and definition
// filters. Definition selects a source instruction ID in a reaching-definitions
// row's definitions array. Instruction selects the load independently.
// Optional transferSourceOffset, transferDestinationOffset and transferRelation
// select only memoryTransferOverlap observations, by explicit numeric producer
// fields. Missing offsets do not match zero; relation 0 is explicitly unknown.
// Coverage is unfiltered and no safety or alias proof is inferred.
// pointerOrigins retains dereferences; pointerOriginValues separately projects
// completed computed producer rows with exact temp identity, not a slot or
// dereference selector. Neither implies a uniquely resolved pointer.
// localInitializationPartitions exposes completed computed partition records;
// slot selects explicit numeric membership, never an initialization proof.
// Coverage.localStoreLivenessDetails retains only explicit producer scope,
// unsupported IDs, and supplied stage metadata; no completeness inferred.
// memoryCopies includes raw typed operands: only Temp-kind operands match
// temporary and Slot-kind operands match slot. No pointer origin inferred.
// indexRanges requires a completed computed indexRangeBatch; coverage keeps
// that original stage. A reported offset is never permission to dereference.
// useDef is the separate completed value-use stage. Instruction selects
// use instruction, definition selects an explicit instruction-kind definition;
// value IDs are not interpreted as temporaries or local slots.
// lowirValueTypes projects raw compiler LowIR type rows by source namespace,
// not inferred C++ type spelling. A numeric slot and temporary are distinct.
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
