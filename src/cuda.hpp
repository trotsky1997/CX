// SPDX-License-Identifier: Apache-2.0
#pragma once
#include "cx.hpp"

namespace cx {
struct CudaBackend {
    Path nvcc;
    Strings compile, search, link;
    Json identity;
};

bool cuda_requested(const Options &);
void select_cuda(Compiler &, const Plan &, const Options &);
int cuda_command(const Options &);
void cuda_project(std::map<Path, string> &, const Options &, const string &safety);
} // namespace cx
