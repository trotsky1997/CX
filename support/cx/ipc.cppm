// SPDX-License-Identifier: Apache-2.0
module;
#include <chrono>
#include <cstddef>
#include <cstdint>
#include <deque>
#include <expected>
#include <limits>
#include <memory>
#include <optional>
#include <span>
#include <stop_token>
#include <string>
#include <string_view>
#include <unordered_map>
#include <utility>
#include <vector>
#include "cx/core/buffer.hpp"
#include "cx/core/stream.hpp"
#include "cx/app/pipe.hpp"
#include <functional>
export module cx.ipc;
export import cx.core;
export import cx.app;
export extern "C++" {
#include "cx/ipc.hpp"
}
