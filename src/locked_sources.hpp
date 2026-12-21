// SPDX-License-Identifier: Apache-2.0
#pragma once
#include "cx.hpp"

namespace cx {
// These operations consume the existing lock directly. They never invoke
// the compiler, re-resolve versions or contact a registry.
struct LockedSources {
    bool check = false;
    bool all = false;
};
int locked_sources(const Options &, const LockedSources &);
int prune_locked_sources(const Options &);
string git_archive_key(const Path &root, const string &url, const string &commit);
} // namespace cx
