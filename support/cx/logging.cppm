// SPDX-License-Identifier: Apache-2.0
module;
#include <functional>
#include <optional>
#include <expected>
#include <utility>
#include <chrono>
#include <cstddef>
#include <cstdint>
#include <filesystem>
#include <fstream>
#include <iosfwd>
#include <memory>
#include <mutex>
#include <source_location>
#include <span>
#include <string>
#include <string_view>
#include <variant>
#include <vector>
// The projection headers use these containers. Keep their declarations
// in the global fragment regardless of which sibling module imports first.
#include <deque>
#include <map>
#include <algorithm>
#include <stdexcept>
#include <cx/core/result.hpp>
export module cx.logging;
export import cx.core;
export extern "C++" {
#include "cx/logging.hpp"
}
