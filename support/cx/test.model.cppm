// SPDX-License-Identifier: Apache-2.0
module;
#include <algorithm>
#include <cstddef>
#include <functional>
#include <memory>
#include <optional>
#include <set>
#include <span>
#include <string>
#include <string_view>
#include <utility>
#include <vector>
#include "cx/test/parameterized.hpp"
#include "cx/model.hpp"
export module cx.test.model;
export import cx.test;
export import cx.model;
export extern "C++" {
#include "cx/test/table.hpp"
}
