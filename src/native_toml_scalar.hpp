// SPDX-License-Identifier: Apache-2.0
#pragma once
#include <cstddef>
#include <cstdint>
#include <string_view>

namespace cx::toml_native {
enum class ScalarKind { integer, floating, boolean, offset_date_time, local_date_time, local_date, local_time };
enum class ScalarStatus { valid, invalid, unsupported };
struct ScalarResult {
    ScalarStatus status = ScalarStatus::invalid;
    ScalarKind kind = ScalarKind::integer;
    std::size_t errorOffset = 0;
    std::int64_t integer = 0;
    double floating = 0.0;
    bool boolean = false;
    bool floatingFinite = true;
};
// Exact, complete counted scalar token, without surrounding whitespace.
// Date/time syntax is validated here; its lossless spelling stays in the caller's source span.
ScalarResult parse_scalar(std::string_view token) noexcept;
}
