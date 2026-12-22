// SPDX-License-Identifier: Apache-2.0
module;
#include <cstddef>
#include <optional>
#include <string>
#include <string_view>
#include <type_traits>
#include <utility>

export module cx.core.model;
export import cx.core;
export import cx.model;
export import cx.json;

// Export the bridge's ordinary C++ entities with global-module attachment.
// This preserves the identity of the header API across mixed header/module
// translation units while keeping the ADL hooks visible to importing code.
#define CX_CORE_MODEL_BUILDING_MODULE 1
export extern "C++" {
#include "cx/core/model.hpp"
}
#undef CX_CORE_MODEL_BUILDING_MODULE
