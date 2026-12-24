// SPDX-License-Identifier: Apache-2.0
#pragma once
#include "unit.hpp"
#if defined(CHECK) || defined(REQUIRE) || defined(SKIP)
#error "cx-test short assertion names are already defined; include cx/test/unit.hpp and use CX_CHECK/CX_REQUIRE/CX_SKIP"
#endif
#define CHECK(...) CX_CHECK(__VA_ARGS__)
#define REQUIRE(...) CX_REQUIRE(__VA_ARGS__)
#define SKIP(reason) CX_SKIP(reason)
