// SPDX-License-Identifier: Apache-2.0
module;
#include <array>
#include <cstddef>
#include <cstdint>
#include <cstdio>
#ifdef _WIN32
#include <cwchar>
#endif
#include <expected>
#include <memory>
#include <optional>
#include <string_view>
#include <utility>

export module cx.fs;
export import cx.core;

// The ordinary header and named module declare the same C++ entities.
// Access control inside File remains private, including its FILE* primitives.
#define CX_FS_BUILDING_MODULE 1
export extern "C++" {
#include "cx/fs/file.hpp"
}
#undef CX_FS_BUILDING_MODULE
