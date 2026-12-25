// SPDX-License-Identifier: Apache-2.0
#pragma once
#include "context.hpp"

namespace cx::analyzer::detail {
// Native LowIR graph encodes defined_function as integer zero. Effects
// records use "defined-function"; legacy normalized reports use "direct"
// or omit targetKind. All explicitly unsupported kinds remain unavailable.
inline bool reported_defined_target(const Json& row) {
    if (!row.contains("targetKind")) return true;
    const auto& kind = row.at("targetKind");
    if (kind.is_number_integer()) return kind == 0;
    return kind.is_string() && (kind == "defined-function" || kind == "direct");
}
}
