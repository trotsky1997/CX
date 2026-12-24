// SPDX-License-Identifier: Apache-2.0
#pragma once
#include "cx.hpp"

namespace cx {

// Maps manifest components to the selected native test project. The project
// object is retained intact so graph arguments and configuration survive.
Json native_test_component_plan(const Json& project, const Json& manifest);

}
