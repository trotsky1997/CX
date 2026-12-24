// SPDX-License-Identifier: Apache-2.0
#pragma once

#include "native_catalog.hpp"

namespace cx::upstream_native {

struct BcrModuleDeps {
    Json dependencies = Json::array();
    Json issues = Json::array();
};

// Extract literal bazel_dep declarations from a supplied MODULE.bazel.
// Positions use zero-based byte offsets and one-based lines and byte columns.
// Unsupported declarations are reported in issues and are never evaluated.
BcrModuleDeps parse_bcr_module_deps(const string& text, const string& path);

} // namespace cx::upstream_native
