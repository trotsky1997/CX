#pragma once
// SPDX-License-Identifier: Apache-2.0
#ifndef CX_APP_BUILDING_MODULE
#include <cx/core/owned_text.hpp>
#include <cstddef>
#include <cstdint>
#include <expected>
#include <optional>
#include <string_view>
#endif

namespace cx::app {

enum class EnvironmentOperation : std::uint8_t { read, set, unset };
enum class EnvironmentErrorCode : std::uint8_t {
    empty_name, invalid_name, embedded_nul, invalid_utf8, too_large,
    not_found, native_failure, changed_during_read
};

class EnvironmentError {
    EnvironmentErrorCode code_;
    EnvironmentOperation operation_;
    std::size_t byte_offset_;
    std::uint32_t native_code_;
  public:
    constexpr EnvironmentError(EnvironmentErrorCode code, EnvironmentOperation op,
                               std::size_t offset = 0, std::uint32_t native = 0) noexcept
        : code_(code), operation_(op), byte_offset_(offset), native_code_(native) {}
    [[nodiscard]] constexpr EnvironmentErrorCode code() const noexcept { return code_; }
    [[nodiscard]] constexpr EnvironmentOperation operation_id() const noexcept { return operation_; }
    [[nodiscard]] constexpr std::size_t byte_offset() const noexcept { return byte_offset_; }
    [[nodiscard]] constexpr std::uint32_t native_code() const noexcept { return native_code_; }
    constexpr bool operator==(const EnvironmentError &) const noexcept = default;
};

struct EnvReadOptions { std::size_t max_bytes = 1024 * 1024; };

// Calls and all other process-environment readers/writers must be serialized
// by the caller, including external code using getenv/setenv or platform APIs.
[[nodiscard]] Result<std::optional<Text>, EnvironmentError>
env(TextView name, EnvReadOptions options = {});
[[nodiscard]] Result<void, EnvironmentError> set_env(TextView name, TextView value);
[[nodiscard]] Result<void, EnvironmentError> unset_env(TextView name);

} // namespace cx::app
