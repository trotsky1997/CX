// SPDX-License-Identifier: Apache-2.0
module;
#include <memory>
#include <string>
#include <vector>
#include <cx/test/unit.hpp>
#include <cx/regex.hpp>
export module cx.test.filter;
export import cx.test;
export import cx.regex;
export extern "C++" {
#include "cx/test/filter.hpp"
#include "cx/test/named_case_filter.hpp"
}
