#pragma once

#include "cxlint.hpp"

#include <cstdint>
#include <optional>
#include <string>
#include <string_view>
#include <vector>

namespace cx::lint {

inline constexpr std::string_view return_pointer_origin_rule_id = "return-pointer-origin";

enum class ReturnPointerOriginKind {
    unknown,
    non_local,
    local_slot,
};

struct ReturnPointerSourcePoint {
    std::uint64_t line = 0;
    std::uint64_t column = 0;
};

// Normalized, owning representation of an explicit CXC LowIR ReturnPointerOrigins entry.
// Projection depends strictly on explicit origin evidence, unknown-ambiguity state,
// source identity, and exact source point; names are metadata only.
struct ReturnPointerOriginEntry {
    std::optional<std::string> source;
    std::optional<ReturnPointerSourcePoint> point;
    std::vector<ReturnPointerOriginKind> origins;
    bool has_unknown_ambiguity = false;
    std::string function_name;
    std::string slot_name;
};

struct ReturnPointerOriginsReport {
    std::string source;
    std::vector<ReturnPointerOriginEntry> entries;
};

// Projects warnings only for entries bound to current_source with positive local_slot
// evidence, no unknown ambiguity, and a valid exact source point in source.
std::vector<Finding> return_pointer_origin_findings(std::string_view source,
                                                    std::string_view current_source,
                                                    const ReturnPointerOriginsReport& report);

} // namespace cx::lint
