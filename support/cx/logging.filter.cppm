// SPDX-License-Identifier: Apache-2.0
module;
#include <atomic>
#include <memory>
#include <variant>
#include <cx/regex.hpp>
#include <cx/logging/logger.hpp>
export module cx.logging.filter;
export import cx.logging;
export import cx.regex;
export extern "C++" {
#include "cx/logging/filter.hpp"
#include "cx/logging/category_filter.hpp"
}
