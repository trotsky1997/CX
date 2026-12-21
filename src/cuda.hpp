// SPDX-License-Identifier: Apache-2.0
#pragma once
#include "cx.hpp"

namespace cx {
struct CudaBackend {
    Path driver;
    bool clang = false;
    Strings compile, search, link;
    // NVCC combines all passes. Clang needs one host and N device scans.
    std::vector<Strings> scans(const Strings &args) const;
    Json identity;
};

bool cuda_requested(const Options &);
void select_cuda(Compiler &, const Plan &, const Options &);
int cuda_command(const Options &);
void cuda_project(std::map<Path, string> &, const Options &, const string &safety);
} // namespace cx
