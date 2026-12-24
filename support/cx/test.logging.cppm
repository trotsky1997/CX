// SPDX-License-Identifier: Apache-2.0
module;
#include <cstddef>
#include <vector>
#include <cx/logging/logger.hpp>
#include <cx/test/unit.hpp>
export module cx.test.logging;
export import cx.test;
export import cx.logging;
export extern "C++" {
#include "cx/test/logging.hpp"
}
