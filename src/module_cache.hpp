// SPDX-License-Identifier: Apache-2.0
#pragma once
#include "cx.hpp"

namespace cx {
struct Inputs;

// A project can import SDK modules but cannot promote its own build products
// into the cross-project store. Only a fresh scan can start a shared action.
struct ModuleCache {
    Path directory;
    string key, closure, status;
    void plan(const Path &root, const Compiler &cc, Inputs &inputs, const Path &file,
              const string &name, const Strings &flags, const string &preprocessed,
              const string &deps);
    bool build(const Compiler &cc, const Strings &command, const std::vector<Path> &outputs,
               const string &name, string &diagnostics);
    Json report() const;
};

Json module_cache_stats(const Path &root);
} // namespace cx
