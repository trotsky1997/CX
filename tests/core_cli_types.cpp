// SPDX-License-Identifier: Apache-2.0
#if defined(CX_CORE_FIRST)
#include <cx/core/bounded.hpp>
#include "cx.hpp"
#else
#include "cx.hpp"
#include <cx/core/bounded.hpp>
#endif
#include <concepts>
#include <stdexcept>
#include <type_traits>
#include <utility>

static_assert(std::same_as<cx::Result<int>, std::expected<int, cx::Error>>);
static_assert(!std::same_as<cx::Error, cx::internal::Failure>);
static_assert(std::is_base_of_v<std::runtime_error, cx::internal::Failure>);
static_assert(std::same_as<decltype(cx::run_process(std::declval<const cx::Path &>(),
                                                    std::declval<const cx::Strings &>(),
                                                    std::declval<const cx::Path &>())),
                           cx::internal::ProcessResult>);

cx::Result<int> checked_cli_value(int input) {
    auto value = cx::Bounded<int, 0, 7>::make(input);
    if (!value)
        return std::unexpected(value.error());
    return value->value();
}
