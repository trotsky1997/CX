// SPDX-License-Identifier: Apache-2.0
module;
#include <stop_token>
#include <chrono>
#include <expected>
#include <filesystem>
#include <algorithm>
#include <array>
#include <atomic>
#include <charconv>
#include <chrono>
#include <compare>
#include <condition_variable>
#include <concepts>
#include <cstddef>
#include <cstdint>
#include <cstdio>
#include <cwchar>
#include <deque>
#include <exception>
#include <expected>
#include <filesystem>
#include <functional>
#include <future>
#include <iterator>
#include <limits>
#include <memory>
#include <mutex>
#include <new>
#include <optional>
#include <ranges>
#include <span>
#include <stdexcept>
#include <stop_token>
#include <string>
#include <string_view>
#include <system_error>
#include <thread>
#include <tuple>
#include <type_traits>
#include <utility>
#include <variant>
#include <vector>

export module cx.fs;
export import cx.core;
export import cx.async;

#define CX_FS_BUILDING_MODULE 1
export extern "C++" {
#include "cx/fs.hpp"
}
#undef CX_FS_BUILDING_MODULE
