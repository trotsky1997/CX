#include "cxlint_lowir_region_rules.hpp"

#include <filesystem>
#include <string>
#include <type_traits>
#include <utility>

namespace cx::lint {
namespace {

std::string source_identity(std::string_view value) {
    if (value.empty() || value.find('\0') != std::string_view::npos) return {};
    std::string path(value);
    for (char& c : path) if (c == '\\') c = '/';
    return std::filesystem::path(path).lexically_normal().generic_string();
}

bool valid_location(std::string_view source, const std::string& identity,
                    const std::optional<LowIRLocation>& location) {
    if (!location || identity.empty() || source_identity(location->source) != identity)
        return false;
    const auto range = location->bytes;
    return range.offset < source.size() &&
           range.length <= source.size() - range.offset;
}

} // namespace

std::vector<Finding> lowir_region_findings(
    std::string_view source, std::string_view current_source,
    std::span<const LowIRRegionObservation> observations) {
    std::vector<Finding> findings;
    const auto identity = source_identity(current_source);
    if (identity.empty()) return findings;
    for (const auto& observation : observations) {
        std::visit([&](const auto& item) {
            using T = std::decay_t<decltype(item)>;
            if (!valid_location(source, identity, item.location)) return;
            Finding finding;
            if constexpr (std::is_same_v<T, LocalMemoryRangeObservation>) {
                if (item.status != MemoryRangeStatus::outside_slot) return;
                finding.rule = "cx.local-memory-outside-slot";
                finding.message = "LowIR identifies a local memory access outside its slot";
            } else if constexpr (std::is_same_v<T, LocalStoreLivenessObservation>) {
                if (item.status != StoreLivenessStatus::definitely_overwritten) return;
                finding.rule = "cx.local-store-overwritten";
                finding.message = "LowIR identifies a local store definitely overwritten before it is read";
            } else if constexpr (std::is_same_v<T, AffineLoopBoundsObservation>) {
                if (item.status != LoopBoundsStatus::outside_bounds) return;
                finding.rule = "cx.affine-loop-outside-bounds";
                finding.message = "LowIR identifies an affine loop access outside its bounds";
            }
            finding.offset = item.location->bytes.offset;
            finding.length = item.location->bytes.length;
            findings.push_back(std::move(finding));
        }, observation);
    }
    return findings;
}

} // namespace cx::lint
