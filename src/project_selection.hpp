// SPDX-License-Identifier: Apache-2.0
#pragma once
#include "cx.hpp"

namespace cx {
// These overloads preserve the current-directory API for existing internal
// callers, while allowing explicitly opted-in project operations.
int dispatch(const Options &, const Path &manifest_directory);
int config_command(const Options &, const Path &manifest_directory);
int edit_dependency(const Options &, const Path &manifest_directory);
} // namespace cx
