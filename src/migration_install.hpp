// SPDX-License-Identifier: Apache-2.0
#pragma once
#include "cx.hpp"

namespace cx::migration {
struct InstallInputs {
    string reference_prefix, candidate_prefix, reference_manifest, candidate_manifest;
};
int install_check(const Options &, const InstallInputs &);
Path install_directory(const string &name);
Json compare_installations(const InstallInputs &, const Json &receipt, const string &profile,
                           const Path &record);
} // namespace cx::migration
