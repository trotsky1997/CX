// SPDX-License-Identifier: Apache-2.0
module;

export module cx.async;
export import cx.core;

#define CX_ASYNC_BUILDING_MODULE 1
export extern "C++" {
#include "cx/async.hpp"
}
#undef CX_ASYNC_BUILDING_MODULE
