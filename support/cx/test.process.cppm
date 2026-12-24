// SPDX-License-Identifier: Apache-2.0
module;
#include <optional>
#include <string_view>
#include <cx/app/capture.hpp>
#include <cx/test/unit.hpp>
export module cx.test.process;
export import cx.test;
export import cx.app;
export extern "C++" {
#include "cx/test/process.hpp"
}
