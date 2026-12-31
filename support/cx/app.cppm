// SPDX-License-Identifier: Apache-2.0
module;
#include <algorithm>
#include <array>
#include <chrono>
#include <compare>
#include <concepts>
#include <cstddef>
#include <cstdint>
#include <expected>
#include <filesystem>
#include <functional>
#include <iterator>
#include <limits>
#include <memory>
#include <new>
#include <optional>
#include <ranges>
#include <span>
#include <stdexcept>
#include <stop_token>
#include <string>
#include <string_view>
#include <system_error>
#include <type_traits>
#include <utility>
#include <vector>

export module cx.app;
export import cx.core;

#define CX_APP_BUILDING_MODULE 1
export extern "C++" {
#include "cx/app.hpp"
}
#undef CX_APP_BUILDING_MODULE
