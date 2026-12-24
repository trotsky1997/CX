// SPDX-License-Identifier: Apache-2.0
module;
#include <stop_token>
#include <chrono>
#include <expected>
#include <filesystem>
#include <algorithm>
#include <array>
#include <charconv>
#include <chrono>
#include <cctype>
#include <compare>
#include <concepts>
#include <cstddef>
#include <cstdint>
#include <cstring>
#include <deque>
#include <exception>
#include <expected>
#include <functional>
#include <limits>
#include <map>
#include <memory>
#include <numeric>
#include <optional>
#include <set>
#include <span>
#include <stdexcept>
#include <string>
#include <string_view>
#include <system_error>
#include <type_traits>
#include <utility>
#include <variant>
#include <vector>

export module cx.http;
export import cx.core;
export import cx.net;

#define CX_HTTP_BUILDING_MODULE 1
export extern "C++" {
#include "cx/http.hpp"
}
#undef CX_HTTP_BUILDING_MODULE
