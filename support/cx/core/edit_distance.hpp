#pragma once
// SPDX-License-Identifier: Apache-2.0
#ifndef CX_CORE_BUILDING_MODULE

#include "unicode.hpp"

#include <algorithm>
#include <cstddef>
#include <limits>
#include <optional>
#include <span>
#include <string>
#include <utility>
#include <vector>

namespace cx {

// Levenshtein distance over Unicode scalar values. Each insertion, deletion,
// or substitution costs one. No normalization or case folding is performed.
// Returns nullopt when the distance exceeds max_distance.
[[nodiscard]] inline std::optional<std::size_t>
edit_distance(TextView a, TextView b,
              std::optional<std::size_t> max_distance = std::nullopt) {
    std::size_t n = a.code_points();
    std::size_t m = b.code_points();
    if (n > m) {
        std::swap(a, b);
        std::swap(n, m);
    }

    const std::size_t limit = std::min(max_distance.value_or(m), m);
    if (m - n > limit) return std::nullopt;
    if (n == 0) return m;

    // Values above the limit are represented by a single sentinel. Avoid
    // overflow when the caller supplies the largest possible bound.
    const std::size_t infinity = limit == std::numeric_limits<std::size_t>::max()
                                     ? limit : limit + 1;
    const auto increment = [infinity](std::size_t value) noexcept {
        return value < infinity ? value + 1 : infinity;
    };

    std::vector<char32_t> columns;
    columns.reserve(n);
    for (const auto scalar : scalars(a)) columns.push_back(scalar.value);

    // Only the shorter input is stored. Entries outside the active band
    // are treated as infinity, and are never read from a previous row.
    std::vector<std::size_t> previous(n + 1, infinity);
    std::vector<std::size_t> current(n + 1, infinity);
    std::size_t previous_lo = 0;
    std::size_t previous_hi = std::min(n, limit);
    for (std::size_t j = 0; j <= previous_hi; ++j) previous[j] = j;

    std::size_t i = 0;
    for (const auto scalar : scalars(b)) {
        ++i;
        const std::size_t lo = i > limit ? i - limit : 0;
        const std::size_t hi = i >= n || limit >= n - i ? n : i + limit;
        if (lo > hi) return std::nullopt;

        std::size_t row_min = infinity;
        if (lo == 0) {
            current[0] = i;
            row_min = i;
        }
        for (std::size_t j = std::max(std::size_t{1}, lo); j <= hi; ++j) {
            const std::size_t above = j >= previous_lo && j <= previous_hi
                                          ? previous[j] : infinity;
            const std::size_t diagonal = j - 1 >= previous_lo && j - 1 <= previous_hi
                                             ? previous[j - 1] : infinity;
            const std::size_t left = j > lo ? current[j - 1] : infinity;
            const std::size_t substitution = columns[j - 1] == scalar.value
                                                 ? diagonal : increment(diagonal);
            current[j] = std::min({increment(above), increment(left), substitution});
            row_min = std::min(row_min, current[j]);
        }
        if (row_min > limit) return std::nullopt;
        previous.swap(current);
        previous_lo = lo;
        previous_hi = hi;
    }
    if (n < previous_lo || n > previous_hi || previous[n] > limit)
        return std::nullopt;
    return previous[n];
}

struct EditSuggestion {
    std::size_t index;
    std::size_t distance;
    constexpr bool operator==(const EditSuggestion &) const noexcept = default;
};

// Return the closest candidate within the optional inclusive bound. Ties
// retain the first candidate in input order. The result contains an index
// rather than a borrowed view of the candidate text.
[[nodiscard]] inline std::optional<EditSuggestion>
nearest_suggestion(TextView query, std::span<const TextView> candidates,
                   std::optional<std::size_t> max_distance = std::nullopt) {
    std::optional<EditSuggestion> best;
    auto bound = max_distance;
    for (std::size_t i = 0; i < candidates.size(); ++i) {
        const auto distance = edit_distance(query, candidates[i], bound);
        if (distance && (!best || *distance < best->distance)) {
            best = EditSuggestion{i, *distance};
            if (*distance == 0) break;
            // Later candidates must improve the distance to win.
            bound = *distance - 1;
        }
    }
    return best;
}

} // namespace cx

#endif // CX_CORE_BUILDING_MODULE
