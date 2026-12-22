#pragma once
// SPDX-License-Identifier: Apache-2.0
#include <cstdint>
#include <expected>
#include <string_view>

namespace cx {

enum class ErrorCode : std::uint8_t {
    out_of_range,
    overflow,
    division_by_zero,
    invalid_shift,
};

enum class CoreOperation : std::uint8_t {
    none,
    bounded_make,
    try_cast,
    try_add,
    try_sub,
    try_mul,
    try_div,
    try_mod,
    try_shl,
    try_at,
    slice,
};

// Fixed-size owning error value with stable string codes and operation IDs.
// Never allocates and never borrows caller strings or raw inputs.
class Error {
    ErrorCode kind_;
    CoreOperation operation_;

  public:
    Error() = delete;

    constexpr explicit Error(ErrorCode kind,
                             CoreOperation operation = CoreOperation::none) noexcept
        : kind_(kind), operation_(operation) {}

    [[nodiscard]] static constexpr Error
    out_of_range(CoreOperation operation = CoreOperation::none) noexcept {
        return Error(ErrorCode::out_of_range, operation);
    }

    [[nodiscard]] static constexpr Error
    overflow(CoreOperation operation = CoreOperation::none) noexcept {
        return Error(ErrorCode::overflow, operation);
    }

    [[nodiscard]] static constexpr Error
    division_by_zero(CoreOperation operation = CoreOperation::none) noexcept {
        return Error(ErrorCode::division_by_zero, operation);
    }

    [[nodiscard]] static constexpr Error
    invalid_shift(CoreOperation operation = CoreOperation::none) noexcept {
        return Error(ErrorCode::invalid_shift, operation);
    }

    [[nodiscard]] constexpr ErrorCode kind() const noexcept { return kind_; }

    [[nodiscard]] constexpr CoreOperation operation_id() const noexcept { return operation_; }

    [[nodiscard]] constexpr std::string_view code() const noexcept {
        switch (kind_) {
        case ErrorCode::out_of_range:
            return "cx.core.out_of_range";
        case ErrorCode::overflow:
            return "cx.core.overflow";
        case ErrorCode::division_by_zero:
            return "cx.core.division_by_zero";
        case ErrorCode::invalid_shift:
            return "cx.core.invalid_shift";
        }
        return "cx.core.unknown";
    }

    [[nodiscard]] constexpr std::string_view domain() const noexcept { return "cx.core"; }

    [[nodiscard]] constexpr std::string_view operation() const noexcept {
        switch (operation_) {
        case CoreOperation::none:
            return "";
        case CoreOperation::bounded_make:
            return "Bounded::make";
        case CoreOperation::try_cast:
            return "try_cast";
        case CoreOperation::try_add:
            return "try_add";
        case CoreOperation::try_sub:
            return "try_sub";
        case CoreOperation::try_mul:
            return "try_mul";
        case CoreOperation::try_div:
            return "try_div";
        case CoreOperation::try_mod:
            return "try_mod";
        case CoreOperation::try_shl:
            return "try_shl";
        case CoreOperation::try_at:
            return "try_at";
        case CoreOperation::slice:
            return "slice";
        }
        return "";
    }

    constexpr bool operator==(const Error &) const noexcept = default;
};

template <class T, class E = Error> using Result = std::expected<T, E>;

[[nodiscard]] constexpr Result<void> ok() noexcept { return {}; }

} // namespace cx
