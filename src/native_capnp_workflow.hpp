// SPDX-License-Identifier: Apache-2.0
#pragma once
#include "cx.hpp"
namespace cx {
// Material is generated from these explicit local schema inputs on each call.
// Planning returns owning strings and does not write or launch a tool.
Json builtin_capnp_files(const Path& root, const Json& specification);
}
