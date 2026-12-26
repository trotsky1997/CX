#pragma once
// SPDX-License-Identifier: Apache-2.0
#include "scalar_result_storage.hpp"

namespace cx {

// This concrete fixed-width Native result transfers no borrowed diagnostic
// strings or resources. Error codes are values, never allocated objects.
enum class ScalarError : int {
    out_of_range = 1,
    overflow,
    division_by_zero,
    invalid_shift,
};

struct ScalarUnexpected {
    ScalarError error;
};

// Misuse of a checked accessor reports which alternative was requested.
// Its payload owns no resources; the runtime's exception transport can have
// its own costs. No unchecked value reference is exposed by ScalarResult.
struct BadScalarResultAccess {
    bool requested_value;
};

class ScalarResult {
    ScalarResultStorage storage_;
    bool has_value_;

public:
    constexpr explicit ScalarResult(int value) noexcept
        : storage_{.value = value}, has_value_(true) {}

    constexpr explicit ScalarResult(ScalarUnexpected unexpected) noexcept
        : storage_{.error = static_cast<int>(unexpected.error)}, has_value_(false) {}

    // Trivial scalar union copy/assignment preserves the active member.
    constexpr ScalarResult(const ScalarResult&) noexcept = default;
    constexpr ScalarResult(ScalarResult&&) noexcept = default;
    constexpr ScalarResult& operator=(const ScalarResult&) noexcept = default;
    constexpr ScalarResult& operator=(ScalarResult&&) noexcept = default;

    [[nodiscard]] constexpr bool has_value() const noexcept { return has_value_; }

    [[nodiscard]] constexpr int value() const {
        if (!has_value_)
            throw BadScalarResultAccess{true};
        return storage_.value;
    }

    [[nodiscard]] constexpr ScalarError error() const {
        if (has_value_)
            throw BadScalarResultAccess{false};
        return static_cast<ScalarError>(storage_.error);
    }

    [[nodiscard]] constexpr int value_or(int fallback) const noexcept {
        return has_value_ ? storage_.value : fallback;
    }

    // Scalar assignment starts the chosen member's lifetime, if necessary,
    // and ends the prior member's. Tag publication follows a nonthrowing
    // assignment. Neither operation allocates or retains a borrowed value.
    constexpr void set_value(int value) noexcept {
        storage_.value = value;
        has_value_ = true;
    }

    constexpr void set_error(ScalarError error) noexcept {
        storage_.error = static_cast<int>(error);
        has_value_ = false;
    }
};

} // namespace cx
