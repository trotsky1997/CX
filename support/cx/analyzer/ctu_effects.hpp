// SPDX-License-Identifier: Apache-2.0
#pragma once

#include "context.hpp"

#include <cstddef>
#include <cstdint>
#include <optional>
#include <string>
#include <vector>

namespace cx::analyzer {

// Explicit cross-translation-unit symbol identity: never merge by name or by
// bare integer LowIR symbol ID across distinct material IDs.
struct ProgramSymbol {
    std::string material_id;
    std::uint64_t symbol = 0;

    bool operator==(const ProgramSymbol& other) const {
        return material_id == other.material_id && symbol == other.symbol;
    }

    bool operator!=(const ProgramSymbol& other) const {
        return !(*this == other);
    }

    bool operator<(const ProgramSymbol& other) const {
        if (material_id != other.material_id) return material_id < other.material_id;
        return symbol < other.symbol;
    }
};

// Caller-supplied already-resolved linker symbol edge mapping a program-local
// symbol reference (from.material_id, from.symbol) to its resolved target
// symbol (to.material_id, to.symbol).
struct LinkSymbolEdge {
    ProgramSymbol from;
    ProgramSymbol to;
    Json metadata = Json::object();
};

// Explicit input material with its per-Program interproceduralEffects summary.
struct ProgramEffectsInput {
    std::string material_id;
    Json interprocedural_effects = Json::object();
    Json provenance = Json::object();
    Json function_names = Json::object();
};

struct CtuEffectsLimits {
    std::size_t max_records = 65536;
};

// Compose cross-translation-unit finite may-effect closure from an owning JSON
// request object:
//   {
//     "programs": [ <per-program interproceduralEffects with materialId> ... ]
//                  (or an effects_query response object with "programs"),
//     "linkEdges": [ { "from": {"materialId": "...", "symbol": <uint>},
//                      "to":   {"materialId": "...", "symbol": <uint>} }, ... ],
//     "materialId": "<optional filter>",
//     "symbol": <optional natural uint64 filter>,
//     "snapshot": <optional snapshot echoed in output>,
//     "maxRecords": <optional positive integer bound>
//   }
Json compose_ctu_effects(const Json& request);

// Compose CTU effects from owning JSON arrays (or an effects_query result for
// `programs`) and caller-supplied link-resolution edges.
Json compose_ctu_effects(
    const Json& programs,
    const Json& link_edges,
    const CtuEffectsLimits& limits = {});

// Compose CTU effects from typed inputs containing owning JSON summaries.
Json compose_ctu_effects(
    const std::vector<ProgramEffectsInput>& programs,
    const std::vector<LinkSymbolEdge>& link_edges,
    const CtuEffectsLimits& limits = {});

// Look up a single composed function record by exact (materialId, symbol).
std::optional<Json> find_ctu_function(
    const Json& composed_effects,
    const std::string& material_id,
    std::uint64_t symbol);

} // namespace cx::analyzer
