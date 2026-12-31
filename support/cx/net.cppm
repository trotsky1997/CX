// SPDX-License-Identifier: Apache-2.0
module;
#include <stop_token>
#include <chrono>
#include <expected>
#include <filesystem>
#include <algorithm>
#include <array>
#include <compare>
#include <concepts>
#include <cstddef>
#include <cstdint>
#include <functional>
#include <limits>
#include <memory>
#include <optional>
#include <span>
#include <stdexcept>
#include <string>
#include <string_view>
#include <system_error>
#include <type_traits>
#include <utility>
#include <vector>

export module cx.net;
export import cx.core;

#define CX_NET_BUILDING_MODULE 1
export extern "C++" {
#include "cx/net.hpp"
}
#undef CX_NET_BUILDING_MODULE
