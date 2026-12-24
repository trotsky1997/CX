// SPDX-License-Identifier: Apache-2.0
module;
#include <algorithm>
#include <array>
#include <atomic>
#include <charconv>
#include <concepts>
#include <cstddef>
#include <cstdint>
#include <cstdio>
#include <cwchar>
#include <expected>
#include <filesystem>
#include <functional>
#include <limits>
#include <memory>
#include <new>
#include <optional>
#include <span>
#include <stdexcept>
#include <string>
#include <string_view>
#include <system_error>
#include <type_traits>
#include <utility>
#include <variant>
#include <vector>

export module cx.fs;
export import cx.core;

// Ordinary headers and the named module describe the same C++ entities.
// Native platform headers stay in their backend translation units.
#define CX_FS_BUILDING_MODULE 1
export extern "C++" {
#include "cx/fs.hpp"
}
#undef CX_FS_BUILDING_MODULE
