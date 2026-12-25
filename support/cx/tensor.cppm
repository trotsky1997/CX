// SPDX-License-Identifier: Apache-2.0
module;
#include <array>
#include <cmath>
#include <map>
#include <memory>
#include <set>
#include <unordered_map>
#include <unordered_set>
#include <cstddef>
#include <cstdint>
#include <expected>
#include <filesystem>
#include <limits>
#include <optional>
#include <span>
#include <stop_token>
#include <string>
#include <string_view>
#include <type_traits>
#include <utility>
#include <variant>
#include <vector>
#include <random>
#include <new>
#include <stdexcept>
#include "cx/core/buffer.hpp"

export module cx.tensor;
export import cx.core;

export extern "C++" {
#include "cx/tensor.hpp"
}
