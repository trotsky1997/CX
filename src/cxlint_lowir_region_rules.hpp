#pragma once

#include "cxlint_typed_rules.hpp"

#include <optional>
#include <span>
#include <string_view>
#include <variant>
#include <vector>

namespace cx::lint {

// Normalized LowIR observations. The producer adapter must preserve the report's
// explicit outcomes and bind each location to its actual source identity.
struct LowIRLocation {
    std::string_view source;
    SourceRange bytes;
};

enum class MemoryRangeStatus { unknown, inside_slot, outside_slot };
enum class StoreLivenessStatus { unknown, live, definitely_overwritten };
enum class LoopBoundsStatus { unknown, within_bounds, outside_bounds };

struct LocalMemoryRangeObservation {
    MemoryRangeStatus status = MemoryRangeStatus::unknown;
    std::optional<LowIRLocation> location;
};

struct LocalStoreLivenessObservation {
    StoreLivenessStatus status = StoreLivenessStatus::unknown;
    std::optional<LowIRLocation> location;
};

struct AffineLoopBoundsObservation {
    LoopBoundsStatus status = LoopBoundsStatus::unknown;
    std::optional<LowIRLocation> location;
};

using LowIRRegionObservation = std::variant<LocalMemoryRangeObservation,
    LocalStoreLivenessObservation, AffineLoopBoundsObservation>;

// Locations and source names borrow their backing storage for the duration of
// this call. Missing, foreign, and invalid locations cannot produce findings.
std::vector<Finding> lowir_region_findings(
    std::string_view source, std::string_view current_source,
    std::span<const LowIRRegionObservation> observations);

} // namespace cx::lint
