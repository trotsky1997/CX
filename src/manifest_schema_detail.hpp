// SPDX-License-Identifier: Apache-2.0
#pragma once
#include "cx.hpp"

namespace cx::manifest_detail {
// Use only with a pattern from the embedded schema. Compiled programs
// are retained per thread for the finite set of schema rules.
bool matches_pattern(const string &pattern, const string &text);
}
