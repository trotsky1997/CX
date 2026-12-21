// SPDX-License-Identifier: Apache-2.0
#pragma once
#include "upstream.hpp"

namespace cx {
int conda_compare(const string &a, const string &b);
bool conda_matches(const string &version, const string &build, const string &constraint);
void extract_conda_payload(const Path &, const Path &, Strings &skipped);
void extract_conda(const Path &archive, const Path &extracted, Json &record);
} // namespace cx
