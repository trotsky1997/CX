// SPDX-License-Identifier: Apache-2.0
#pragma once
#include "upstream.hpp"

namespace cx {
Json tap_formula(const Registry &, const string &file, const string &name, const Machine &);
void select_bottle(Json &record, const Json &adapter);
void download_bottle(const string &url, const Path &to);
} // namespace cx
