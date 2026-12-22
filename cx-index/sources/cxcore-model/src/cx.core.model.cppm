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

// Definitions in this export block belong to the bridge module. Its ADL hooks
// are visible at importing applications' model-template instantiation points;
// Core and Model types are the imported types, not duplicate header definitions.
#define CX_CORE_MODEL_BUILDING_MODULE 1
export {
#include "cx/core/model.hpp"
}
#undef CX_CORE_MODEL_BUILDING_MODULE
