#include "cxlint_lowir_region_rules.hpp"

#include <cassert>
#include <limits>
#include <string>
#include <vector>

int main() {
    using namespace cx::lint;
    const std::string source = "store; access; loop;";
    const LowIRLocation store{"src/../sample.cpp", {0, 5}};
    const LowIRLocation access{"sample.cpp", {7, 6}};
    const LowIRLocation loop{"sample.cpp", {15, 4}};
    std::vector<LowIRRegionObservation> observations{
        LocalMemoryRangeObservation{MemoryRangeStatus::unknown, access},
        LocalMemoryRangeObservation{MemoryRangeStatus::inside_slot, access},
        LocalMemoryRangeObservation{MemoryRangeStatus::outside_slot, access},
        LocalStoreLivenessObservation{StoreLivenessStatus::unknown, store},
        LocalStoreLivenessObservation{StoreLivenessStatus::live, store},
        LocalStoreLivenessObservation{StoreLivenessStatus::definitely_overwritten, store},
        AffineLoopBoundsObservation{LoopBoundsStatus::unknown, loop},
        AffineLoopBoundsObservation{LoopBoundsStatus::within_bounds, loop},
        AffineLoopBoundsObservation{LoopBoundsStatus::outside_bounds, loop}
    };
    const auto findings = lowir_region_findings(source, "sample.cpp", observations);
    assert(findings.size() == 3);
    assert(findings[0].rule == "cx.local-memory-outside-slot");
    assert(findings[0].offset == 7 && findings[0].length == 6);
    assert(findings[1].rule == "cx.local-store-overwritten");
    assert(findings[1].offset == 0 && findings[1].length == 5);
    assert(findings[2].rule == "cx.affine-loop-outside-bounds");
    assert(findings[2].offset == 15 && findings[2].length == 4);
    for (const auto& finding : findings) {
        assert(finding.severity == Severity::warning);
        assert(!finding.edit);
    }
    std::vector<LowIRRegionObservation> invalid{
        LocalMemoryRangeObservation{MemoryRangeStatus::outside_slot, std::nullopt},
        LocalMemoryRangeObservation{MemoryRangeStatus::outside_slot, LowIRLocation{"other.cpp", {0, 1}}},
        LocalStoreLivenessObservation{StoreLivenessStatus::definitely_overwritten,
            LowIRLocation{"sample.cpp", {0, std::numeric_limits<std::size_t>::max()}}},
        AffineLoopBoundsObservation{LoopBoundsStatus::outside_bounds,
            LowIRLocation{"sample.cpp", {source.size(), 0}}},
        AffineLoopBoundsObservation{LoopBoundsStatus::outside_bounds,
            LowIRLocation{"sample.cpp", {source.size() + 1, 1}}}
    };
    assert(lowir_region_findings(source, "sample.cpp", invalid).empty());
    assert(lowir_region_findings(source, "", observations).empty());
    assert(lowir_region_findings(source, "other.cpp", observations).empty());
}
