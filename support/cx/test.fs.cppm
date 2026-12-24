// SPDX-License-Identifier: Apache-2.0
module;
#include <memory>
#include <optional>
#include <source_location>
#include <string>
#include <string_view>
#include <vector>
#include <cx/fs/temporary.hpp>
#include <cx/test/unit.hpp>
export module cx.test.fs;
export import cx.test;
export import cx.fs;
export extern "C++" {
#include "cx/test/temporary.hpp"
}
