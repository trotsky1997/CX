// SPDX-License-Identifier: Apache-2.0
#pragma once
#include "document.hpp"
#include "filesystem.hpp"

namespace cx::msvc {
Json material_input(const Json& dependency, const Json& requiredProfile, const Path& root);
} // namespace cx::msvc
