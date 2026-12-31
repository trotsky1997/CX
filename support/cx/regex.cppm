// SPDX-License-Identifier: Apache-2.0
module;
#include <algorithm>
#include <array>
#include <compare>
#include <concepts>
#include <cstddef>
#include <cstdint>
#include <expected>
#include <functional>
#include <limits>
#include <memory>
#include <optional>
#include <span>
#include <stdexcept>
#include <stop_token>
#include <string>
#include <string_view>
#include <system_error>
#include <type_traits>
#include <utility>
#include <variant>
#include <vector>

export module cx.regex;
export import cx.core;

#define CX_REGEX_BUILDING_MODULE 1
export extern "C++" {
#include "cx/regex.hpp"
}
#undef CX_REGEX_BUILDING_MODULE
